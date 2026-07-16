#include "mcp/McpClient.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "McpArguments.h"
#include "McpJson.h"
#include "McpProtocol.h"
#include "McpStdioTransport.h"
#include "runtime/RuntimePaths.h"
#include "tools/HttpClient.h"

namespace {

using devops::mcp::internal::BuildArgumentHelp;
using devops::mcp::internal::BuildToolUsageFromSchema;
using devops::mcp::internal::CloseSessionHandles;
using devops::mcp::internal::EnsureSessionReady;
using devops::mcp::internal::FormatMcpProtocolError;
using devops::mcp::internal::FormatToolContent;
using devops::mcp::internal::GetBoolField;
using devops::mcp::internal::GetObjectField;
using devops::mcp::internal::GetStringField;
using devops::mcp::internal::JsonIdToKey;
using devops::mcp::internal::JsonValue;
using devops::mcp::internal::kJsonRpcVersion;
using devops::mcp::internal::ParseJsonDocument;
using devops::mcp::internal::ParseToolArgumentsForTool;
using devops::mcp::internal::ParseToolsFromResponse;
using devops::mcp::internal::SendRequestAndWait;
using devops::mcp::internal::SerializeJson;

const devops::mcp::McpTool* FindToolByName(const std::vector<devops::mcp::McpTool>& tools,
                                           const std::string& name) {
    for (const auto& tool : tools) {
        if (tool.name == name) {
            return &tool;
        }
    }
    return nullptr;
}

constexpr char kMcpProtocolVersion[] = "2025-06-18";

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return "";
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

std::string FindResponseHeader(const devops::tools::HttpResponse& response,
                               const std::string& header_name) {
    const std::string expected_name = ToLower(header_name);
    for (auto iterator = response.response_headers.rbegin();
         iterator != response.response_headers.rend(); ++iterator) {
        const auto separator = iterator->find(':');
        if (separator == std::string::npos ||
            ToLower(iterator->substr(0, separator)) != expected_name) {
            continue;
        }
        return Trim(iterator->substr(separator + 1));
    }
    return "";
}

bool IsSuccessful(const devops::tools::HttpResponse& response) {
    return response.transport_success && response.status_code >= 200 && response.status_code < 300;
}

std::string BuildHttpError(const devops::tools::HttpResponse& response) {
    if (!response.transport_success) {
        return response.error.empty() ? "MCP HTTP request failed." : response.error;
    }
    return "MCP HTTP request returned status " + std::to_string(response.status_code) +
           (response.body.empty() ? "." : ": " + response.body);
}

std::vector<std::string> BuildHttpHeaders(const devops::mcp::McpServerConfig& server,
                                          const devops::mcp::McpClient::SessionState& session) {
    std::vector<std::string> headers = server.headers;
    headers.push_back("Content-Type: application/json");
    headers.push_back("Accept: application/json, text/event-stream");
    headers.push_back("MCP-Protocol-Version: " + (session.negotiated_protocol_version.empty()
                                                      ? std::string(kMcpProtocolVersion)
                                                      : session.negotiated_protocol_version));
    if (!session.http_session_id.empty()) {
        headers.push_back("MCP-Session-Id: " + session.http_session_id);
    }
    return headers;
}

bool TryParseResponse(const std::string& payload, const std::string& request_id,
                      devops::mcp::internal::JsonValue& response, std::string& error) {
    devops::mcp::internal::JsonValue candidate;
    std::string parse_error;
    if (!devops::mcp::internal::ParseJsonDocument(payload, candidate, parse_error)) {
        error = "Failed to parse MCP HTTP response: " + parse_error;
        return false;
    }

    const auto* id = devops::mcp::internal::GetObjectField(candidate, "id");
    if (id == nullptr || devops::mcp::internal::JsonIdToKey(*id) != request_id ||
        (devops::mcp::internal::GetObjectField(candidate, "result") == nullptr &&
         devops::mcp::internal::GetObjectField(candidate, "error") == nullptr)) {
        return false;
    }

    response = std::move(candidate);
    return true;
}

bool ParseHttpResponse(const std::string& body, const std::string& request_id,
                       devops::mcp::internal::JsonValue& response, std::string& error) {
    const std::string trimmed = Trim(body);
    if (trimmed.empty()) {
        error = "MCP HTTP response is empty.";
        return false;
    }

    const bool is_event_stream = trimmed.rfind("data:", 0) == 0 ||
                                 trimmed.rfind("event:", 0) == 0 ||
                                 trimmed.find("\ndata:") != std::string::npos;
    if (!is_event_stream) {
        if (TryParseResponse(trimmed, request_id, response, error)) {
            return true;
        }
        if (error.empty()) {
            error = "MCP HTTP response does not match the requested JSON-RPC id.";
        }
        return false;
    }

    std::istringstream stream(trimmed);
    std::string line;
    std::string event_data;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            if (!event_data.empty() && TryParseResponse(event_data, request_id, response, error)) {
                return true;
            }
            event_data.clear();
            continue;
        }
        if (line.rfind("data:", 0) == 0) {
            if (!event_data.empty()) {
                event_data.push_back('\n');
            }
            event_data += Trim(line.substr(5));
        }
    }

    if (!event_data.empty() && TryParseResponse(event_data, request_id, response, error)) {
        return true;
    }
    if (error.empty()) {
        error = "MCP HTTP event stream does not contain the requested JSON-RPC response.";
    }
    return false;
}

devops::mcp::internal::JsonValue BuildInitializeRequest(int request_id) {
    using devops::mcp::internal::JsonValue;
    JsonValue request = JsonValue::MakeObject();
    request.object_value["jsonrpc"] = JsonValue::MakeString(devops::mcp::internal::kJsonRpcVersion);
    request.object_value["id"] = JsonValue::MakeNumber(request_id);
    request.object_value["method"] = JsonValue::MakeString("initialize");

    JsonValue params = JsonValue::MakeObject();
    params.object_value["protocolVersion"] = JsonValue::MakeString(kMcpProtocolVersion);
    JsonValue capabilities = JsonValue::MakeObject();
    capabilities.object_value["roots"] = JsonValue::MakeObject();
    params.object_value["capabilities"] = std::move(capabilities);
    JsonValue client_info = JsonValue::MakeObject();
    client_info.object_value["name"] = JsonValue::MakeString("devops_app");
    client_info.object_value["version"] = JsonValue::MakeString("1.0.0");
    params.object_value["clientInfo"] = std::move(client_info);
    request.object_value["params"] = std::move(params);
    return request;
}

}  // namespace

namespace devops::mcp {

McpClient::McpClient() : http_client_(std::make_shared<tools::CurlHttpClient>(30)) {
    LoadConfig();
}

McpClient::McpClient(const std::string& config_path)
    : http_client_(std::make_shared<tools::CurlHttpClient>(30)) {
    if (!LoadFromFile(config_path)) {
        LoadDefaultDemoServer();
        if (last_error_.empty()) {
            last_error_ = "Unable to load MCP config: " + config_path;
        }
    }
}

McpClient::McpClient(const std::string& config_path,
                     std::shared_ptr<const tools::HttpClient> http_client)
    : http_client_(std::move(http_client)) {
    if (http_client_ == nullptr) {
        http_client_ = std::make_shared<tools::CurlHttpClient>(30);
    }
    if (!LoadFromFile(config_path)) {
        LoadDefaultDemoServer();
        if (last_error_.empty()) {
            last_error_ = "Unable to load MCP config: " + config_path;
        }
    }
}

McpClient::~McpClient() {
    CloseSessions();
}

std::vector<McpTool> McpClient::ListTools() const {
    std::vector<McpTool> tools;
    last_error_.clear();

    for (const auto& server : servers_) {
        if (!server.enabled || !SupportsToolDiscovery(server)) {
            continue;
        }

        if (IsDemoServer(server)) {
            auto server_tools = BuildDemoTools(server);
            tools.insert(tools.end(), server_tools.begin(), server_tools.end());
            continue;
        }

        std::string error;
        auto server_tools = LoadToolsForServer(server, error);
        if (!error.empty()) {
            last_error_ = error;
            continue;
        }

        for (auto& tool : server_tools) {
            tool.server_name = server.name;
        }
        tools.insert(tools.end(), server_tools.begin(), server_tools.end());
    }

    return tools;
}

std::vector<McpTool> McpClient::ListKnownTools() const {
    std::vector<McpTool> tools;

    for (const auto& server : servers_) {
        if (!server.enabled || !SupportsToolDiscovery(server)) {
            continue;
        }

        if (IsDemoServer(server)) {
            auto server_tools = BuildDemoTools(server);
            tools.insert(tools.end(), server_tools.begin(), server_tools.end());
            continue;
        }

        const auto session = sessions_.find(server.name);
        if (session == sessions_.end() || session->second == nullptr ||
            !session->second->tools_loaded) {
            continue;
        }

        tools.insert(tools.end(), session->second->cached_tools.begin(),
                     session->second->cached_tools.end());
    }

    return tools;
}

std::vector<McpServerState> McpClient::ListServerStates() const {
    std::vector<McpServerState> states;

    for (const auto& server : servers_) {
        states.push_back({server.name, server.transport, BuildServerLocation(server),
                          BuildServerStatus(server), BuildServerMessage(server), server.enabled});
    }

    return states;
}

McpCallResult McpClient::CallTool(const std::string& name, const std::string& arguments) const {
    last_error_.clear();
    const auto resolution = ResolveTool(name);
    if (!resolution.success) {
        McpCallResult result;
        result.error = resolution.error;
        last_error_ = result.error;
        return result;
    }

    if (IsDemoServer(*resolution.server)) {
        return CallDemoTool(*resolution.server, resolution.tool_name, arguments);
    }

    if (resolution.server->transport == "stdio") {
        return CallStdioTool(*resolution.server, resolution.tool_name, arguments);
    }

    if (IsHttpServer(*resolution.server)) {
        return CallHttpTool(*resolution.server, resolution.tool_name, arguments);
    }

    McpCallResult result;
    result.error = "MCP transport is not implemented yet: " + resolution.server->transport;
    last_error_ = result.error;
    return result;
}

const std::vector<McpServerConfig>& McpClient::ListServers() const {
    return servers_;
}

const std::string& McpClient::LastError() const {
    return last_error_;
}

bool McpClient::LoadConfig() {
    std::vector<std::string> paths;
    const auto packaged_config = runtime::ResolveConfigFile("mcp_servers.json");
    if (!packaged_config.empty()) {
        paths.push_back(packaged_config.string());
    }
    paths.insert(paths.end(), {"config/mcp_servers.json", "../config/mcp_servers.json",
                               "../../config/mcp_servers.json"});

    for (const auto& path : paths) {
        if (LoadFromFile(path)) {
            return true;
        }
    }

    LoadDefaultDemoServer();
    last_error_ = "Unable to load config/mcp_servers.json, fallback to built-in demo MCP server.";
    return false;
}

bool McpClient::LoadFromFile(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        return false;
    }

    std::ostringstream content;
    content << file.rdbuf();

    JsonValue document;
    std::string error;
    if (!ParseJsonDocument(content.str(), document, error)) {
        last_error_ = "Failed to parse " + path + ": " + error;
        return false;
    }

    const JsonValue* servers = GetObjectField(document, "servers");
    if (servers == nullptr || !servers->IsArray()) {
        last_error_ = "Config " + path + " does not contain a valid servers array.";
        return false;
    }

    std::vector<McpServerConfig> loaded_servers;
    for (const auto& entry : servers->array_value) {
        if (!entry.IsObject()) {
            continue;
        }

        McpServerConfig server;
        server.name = GetStringField(entry, "name");
        server.description = GetStringField(entry, "description");
        server.transport = GetStringField(entry, "transport", "mock");
        server.endpoint = GetStringField(entry, "endpoint");
        server.command = GetStringField(entry, "command");
        server.enabled = GetBoolField(entry, "enabled", true);

        const JsonValue* configured_headers = GetObjectField(entry, "headers");
        if (configured_headers != nullptr) {
            if (configured_headers->IsObject()) {
                for (const auto& [name, value] : configured_headers->object_value) {
                    if (value.IsString()) {
                        server.headers.push_back(name + ": " + value.string_value);
                    }
                }
            } else if (configured_headers->IsArray()) {
                for (const auto& value : configured_headers->array_value) {
                    if (value.IsString()) {
                        server.headers.push_back(value.string_value);
                    }
                }
            }
        }

        if (!server.name.empty()) {
            loaded_servers.push_back(std::move(server));
        }
    }

    if (loaded_servers.empty()) {
        last_error_ = "Config " + path + " does not define any usable MCP server.";
        return false;
    }

    servers_ = std::move(loaded_servers);
    last_error_.clear();
    return true;
}

void McpClient::LoadDefaultDemoServer() {
    servers_.clear();
    servers_.push_back(
        {"demo", "Built-in local MCP demo server.", "mock", "local://demo", "", {}, true});
}

void McpClient::CloseSessions() const {
    for (auto& [name, session] : sessions_) {
        if (session != nullptr) {
            CloseSessionHandles(*session);
        }
    }
    sessions_.clear();
}

bool McpClient::IsDemoServer(const McpServerConfig& server) {
    return server.transport == "mock" || server.transport == "demo" ||
           server.endpoint == "local://demo";
}

bool McpClient::SupportsToolDiscovery(const McpServerConfig& server) {
    return IsDemoServer(server) || server.transport == "stdio" || IsHttpServer(server);
}

bool McpClient::IsHttpServer(const McpServerConfig& server) {
    return server.transport == "streamable-http" || server.transport == "http" ||
           server.transport == "https";
}

std::string McpClient::BuildServerLocation(const McpServerConfig& server) {
    if (!server.command.empty()) {
        return server.command;
    }

    if (!server.endpoint.empty()) {
        return server.endpoint;
    }

    return "(not set)";
}

std::string McpClient::BuildServerStatus(const McpServerConfig& server) const {
    if (!server.enabled) {
        return "disabled";
    }

    const auto session_it = sessions_.find(server.name);
    if (session_it != sessions_.end() && session_it->second != nullptr) {
        const SessionState& session = *session_it->second;
        if (session.initialized) {
            return "ready";
        }
        if (!session.runtime_error.empty()) {
            return "error";
        }
    }

    if (IsDemoServer(server)) {
        return "ready";
    }

    if (server.transport == "stdio") {
        return server.command.empty() ? "invalid" : "configured";
    }

    if (IsHttpServer(server)) {
        return server.endpoint.empty() ? "invalid" : "configured";
    }

    return "unknown";
}

std::string McpClient::BuildServerMessage(const McpServerConfig& server) const {
    if (!server.enabled) {
        return "Server is disabled in config.";
    }

    const auto session_it = sessions_.find(server.name);
    if (session_it != sessions_.end() && session_it->second != nullptr &&
        !session_it->second->runtime_error.empty()) {
        return session_it->second->runtime_error;
    }

    if (IsDemoServer(server)) {
        return "Built-in demo server is ready for local MCP command flow.";
    }

    if (server.transport == "stdio") {
        if (server.command.empty()) {
            return "Missing stdio command in config.";
        }
        return "Configured stdio server. Real MCP stdio transport is enabled on first use.";
    }

    if (IsHttpServer(server)) {
        if (server.endpoint.empty()) {
            return "Missing endpoint in config.";
        }
        return "Configured Streamable HTTP server. MCP session starts on first use.";
    }

    return "Unsupported transport: " + server.transport;
}

std::vector<McpTool> McpClient::BuildDemoTools(const McpServerConfig& server) const {
    return {
        {server.name + ".echo", "Return the provided text for MCP connectivity checks.",
         "mcp call " + server.name + ".echo <text>", server.name, R"({"type":"string"})"},
        {server.name + ".project_info",
         "Show basic information about this AI Coding Agent project.",
         "mcp call " + server.name + ".project_info", server.name, R"({"type":"object"})"},
    };
}

std::vector<McpTool> McpClient::LoadToolsForServer(const McpServerConfig& server,
                                                   std::string& error) const {
    error.clear();

    if (IsDemoServer(server)) {
        return BuildDemoTools(server);
    }

    if (IsHttpServer(server)) {
        auto& session = sessions_[server.name];
        if (session == nullptr) {
            session = std::make_unique<SessionState>();
        }

        std::string error;
        if (!EnsureHttpSessionReady(server, *session, error)) {
            last_error_ = error;
            return {};
        }
        if (session->tools_loaded) {
            return session->cached_tools;
        }

        JsonValue request = JsonValue::MakeObject();
        request.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
        request.object_value["id"] = JsonValue::MakeNumber(session->next_request_id++);
        request.object_value["method"] = JsonValue::MakeString("tools/list");
        request.object_value["params"] = JsonValue::MakeObject();

        JsonValue response;
        if (!SendHttpRequest(server, *session, std::move(request), response, error)) {
            session->runtime_error = error;
            last_error_ = error;
            return {};
        }

        const JsonValue* response_error = GetObjectField(response, "error");
        if (response_error != nullptr) {
            error = "MCP tools/list failed: " + SerializeJson(*response_error);
            session->runtime_error = error;
            last_error_ = error;
            return {};
        }

        auto tools = ParseToolsFromResponse(response, error);
        if (!error.empty()) {
            session->runtime_error = error;
            last_error_ = error;
            return {};
        }

        for (auto& tool : tools) {
            tool.server_name = server.name;
            if (tool.usage.empty()) {
                tool.usage = "mcp call " + tool.name;
            }
        }
        session->cached_tools = tools;
        session->tools_loaded = true;
        session->runtime_error.clear();
        return session->cached_tools;
    }

    if (server.transport != "stdio") {
        error = "MCP transport is not implemented yet: " + server.transport;
        return {};
    }

    auto& session = sessions_[server.name];
    if (session == nullptr) {
        session = std::make_unique<SessionState>();
    }

    if (!EnsureSessionReady(server, *session, error)) {
        last_error_ = error;
        return {};
    }

    if (session->tools_loaded) {
        return session->cached_tools;
    }

    JsonValue request = JsonValue::MakeObject();
    request.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    request.object_value["id"] = JsonValue::MakeNumber(session->next_request_id++);
    request.object_value["method"] = JsonValue::MakeString("tools/list");
    request.object_value["params"] = JsonValue::MakeObject();

    JsonValue response;
    if (!SendRequestAndWait(*session, std::move(request), response, error)) {
        session->runtime_error = error;
        last_error_ = error;
        return {};
    }

    const JsonValue* response_error = GetObjectField(response, "error");
    if (response_error != nullptr) {
        error = "MCP tools/list failed: " + SerializeJson(*response_error);
        session->runtime_error = error;
        last_error_ = error;
        return {};
    }

    auto tools = ParseToolsFromResponse(response, error);
    if (!error.empty()) {
        session->runtime_error = error;
        last_error_ = error;
        return {};
    }

    for (auto& tool : tools) {
        tool.server_name = server.name;
        if (tool.usage.empty()) {
            tool.usage = "mcp call " + tool.name;
        }
    }

    session->cached_tools = tools;
    session->tools_loaded = true;
    session->runtime_error.clear();
    return session->cached_tools;
}

bool McpClient::SendHttpRequest(const McpServerConfig& server, SessionState& session,
                                JsonValue request, JsonValue& response, std::string& error) const {
    if (server.endpoint.empty()) {
        error = "Missing Streamable HTTP endpoint in config.";
        return false;
    }
    if (http_client_ == nullptr) {
        error = "MCP HTTP client is not configured.";
        return false;
    }

    const JsonValue* id = GetObjectField(request, "id");
    if (id == nullptr) {
        error = "MCP HTTP request is missing id.";
        return false;
    }
    const std::string request_id = JsonIdToKey(*id);
    if (request_id.empty()) {
        error = "Unsupported MCP HTTP request id.";
        return false;
    }

    const auto http_response = http_client_->Post(
        server.endpoint, BuildHttpHeaders(server, session), SerializeJson(request));
    if (!IsSuccessful(http_response)) {
        error = BuildHttpError(http_response);
        return false;
    }

    const std::string session_id = FindResponseHeader(http_response, "MCP-Session-Id");
    if (!session_id.empty()) {
        session.http_session_id = session_id;
    }
    return ParseHttpResponse(http_response.body, request_id, response, error);
}

bool McpClient::SendHttpNotification(const McpServerConfig& server, SessionState& session,
                                     JsonValue notification, std::string& error) const {
    if (server.endpoint.empty()) {
        error = "Missing Streamable HTTP endpoint in config.";
        return false;
    }
    if (http_client_ == nullptr) {
        error = "MCP HTTP client is not configured.";
        return false;
    }

    const auto http_response = http_client_->Post(
        server.endpoint, BuildHttpHeaders(server, session), SerializeJson(notification));
    if (!IsSuccessful(http_response)) {
        error = BuildHttpError(http_response);
        return false;
    }

    const std::string session_id = FindResponseHeader(http_response, "MCP-Session-Id");
    if (!session_id.empty()) {
        session.http_session_id = session_id;
    }
    return true;
}

bool McpClient::EnsureHttpSessionReady(const McpServerConfig& server, SessionState& session,
                                       std::string& error) const {
    if (session.initialized) {
        return true;
    }

    JsonValue initialize_response;
    if (!SendHttpRequest(server, session, BuildInitializeRequest(session.next_request_id++),
                         initialize_response, error)) {
        session.runtime_error = error;
        session.initialized = false;
        session.tools_loaded = false;
        session.cached_tools.clear();
        return false;
    }

    const JsonValue* error_field = GetObjectField(initialize_response, "error");
    if (error_field != nullptr) {
        error = "MCP initialize failed: " + SerializeJson(*error_field);
        session.runtime_error = error;
        return false;
    }

    const JsonValue* result = GetObjectField(initialize_response, "result");
    if (result == nullptr || !result->IsObject()) {
        error = "MCP initialize response is missing result object.";
        session.runtime_error = error;
        return false;
    }
    const std::string protocol_version = GetStringField(*result, "protocolVersion");
    if (!protocol_version.empty()) {
        session.negotiated_protocol_version = protocol_version;
    }

    JsonValue notification = JsonValue::MakeObject();
    notification.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    notification.object_value["method"] = JsonValue::MakeString("notifications/initialized");
    notification.object_value["params"] = JsonValue::MakeObject();
    if (!SendHttpNotification(server, session, std::move(notification), error)) {
        session.runtime_error = error;
        return false;
    }

    session.initialized = true;
    session.runtime_error.clear();
    return true;
}

const McpServerConfig* McpClient::FindServer(const std::string& server_name) const {
    for (const auto& server : servers_) {
        if (server.name == server_name) {
            return &server;
        }
    }
    return nullptr;
}

std::vector<const McpServerConfig*> McpClient::FindCandidateServersForTool(
    const std::string& tool_name) const {
    std::vector<const McpServerConfig*> matches;

    for (const auto& server : servers_) {
        if (!server.enabled || !SupportsToolDiscovery(server)) {
            continue;
        }

        std::string error;
        const auto tools = LoadToolsForServer(server, error);
        if (!error.empty()) {
            continue;
        }

        for (const auto& tool : tools) {
            if (tool.name == tool_name) {
                matches.push_back(&server);
                break;
            }
        }
    }

    return matches;
}

McpClient::ToolResolution McpClient::ResolveTool(const std::string& requested_name) const {
    const auto separator = requested_name.find('.');
    if (separator != std::string::npos) {
        const std::string server_name = requested_name.substr(0, separator);
        const std::string tool_name = requested_name.substr(separator + 1);

        const McpServerConfig* server = FindServer(server_name);
        if (server == nullptr) {
            return {false, nullptr, "", "Unknown MCP server: " + server_name};
        }
        if (!server->enabled) {
            return {false, nullptr, "", "MCP server is disabled: " + server_name};
        }

        if (IsDemoServer(*server)) {
            if (tool_name != "echo" && tool_name != "project_info") {
                return {false, nullptr, "", "Unknown MCP tool: " + requested_name};
            }
            return {true, server, tool_name, ""};
        }

        std::string error;
        const auto tools = LoadToolsForServer(*server, error);
        if (!error.empty()) {
            return {false, nullptr, "", error};
        }

        for (const auto& tool : tools) {
            if (tool.name == tool_name) {
                return {true, server, tool_name, ""};
            }
        }

        return {false, nullptr, "", "Unknown MCP tool on server " + server_name + ": " + tool_name};
    }

    const auto matches = FindCandidateServersForTool(requested_name);
    if (matches.empty()) {
        return {false, nullptr, "", "Unknown MCP tool: " + requested_name};
    }

    if (matches.size() > 1) {
        std::ostringstream output;
        output << "Ambiguous MCP tool: " << requested_name << ". Try one of: ";
        for (std::size_t i = 0; i < matches.size(); ++i) {
            if (i > 0) {
                output << ", ";
            }
            output << matches[i]->name << "." << requested_name;
        }
        return {false, nullptr, "", output.str()};
    }

    return {true, matches.front(), requested_name, ""};
}

McpCallResult McpClient::CallDemoTool(const McpServerConfig& server, const std::string& tool_name,
                                      const std::string& arguments) const {
    McpCallResult result;

    if (tool_name == "echo") {
        result.success = true;
        result.output = "[" + server.name + "] MCP echo: " + arguments;
        return result;
    }

    if (tool_name == "project_info") {
        result.success = true;
        result.output = "MCP server: " + server.name +
                        "\n"
                        "Transport: " +
                        server.transport +
                        "\n"
                        "Location: " +
                        BuildServerLocation(server) +
                        "\n"
                        "Project: AI Coding Agent\n"
                        "Language: C++17\n"
                        "Interface: terminal TUI\n"
                        "Build system: CMake\n"
                        "MCP tools: echo, project_info";
        return result;
    }

    result.error = "Unknown MCP tool: " + server.name + "." + tool_name;
    return result;
}

McpCallResult McpClient::CallStdioTool(const McpServerConfig& server, const std::string& tool_name,
                                       const std::string& arguments) const {
    McpCallResult result;
    auto& session = sessions_[server.name];
    if (session == nullptr) {
        session = std::make_unique<SessionState>();
    }

    std::string error;
    if (!EnsureSessionReady(server, *session, error)) {
        result.error = error;
        last_error_ = result.error;
        return result;
    }

    std::string usage;
    std::string metadata_error;
    const auto tools = LoadToolsForServer(server, metadata_error);
    const McpTool* tool = FindToolByName(tools, tool_name);
    if (tool != nullptr) {
        usage = tool->usage;
    }

    JsonValue parsed_arguments;
    if (!ParseToolArgumentsForTool(arguments, tool, parsed_arguments, error)) {
        result.error = "Invalid MCP arguments for '" + tool_name + "': " + error + "\n" +
                       BuildArgumentHelp(tool_name, usage);
        last_error_ = result.error;
        return result;
    }

    JsonValue request = JsonValue::MakeObject();
    request.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    request.object_value["id"] = JsonValue::MakeNumber(session->next_request_id++);
    request.object_value["method"] = JsonValue::MakeString("tools/call");

    JsonValue params = JsonValue::MakeObject();
    params.object_value["name"] = JsonValue::MakeString(tool_name);
    params.object_value["arguments"] = std::move(parsed_arguments);
    request.object_value["params"] = std::move(params);

    JsonValue response;
    if (!SendRequestAndWait(*session, std::move(request), response, error)) {
        session->runtime_error = error;
        result.error = error;
        last_error_ = result.error;
        return result;
    }

    const JsonValue* response_error = GetObjectField(response, "error");
    if (response_error != nullptr) {
        result.error = "MCP tool call failed for '" + tool_name +
                       "': " + FormatMcpProtocolError(*response_error) + "\n" +
                       BuildArgumentHelp(tool_name, usage);
        session->runtime_error = result.error;
        last_error_ = result.error;
        return result;
    }

    const JsonValue* response_result = GetObjectField(response, "result");
    if (response_result == nullptr || !response_result->IsObject()) {
        result.error =
            "MCP tool call failed for '" + tool_name + "': response is missing result object.";
        session->runtime_error = result.error;
        last_error_ = result.error;
        return result;
    }

    const bool is_error = GetBoolField(*response_result, "isError", false);
    const std::string formatted_output = FormatToolContent(*response_result);
    if (is_error) {
        result.error =
            "MCP tool returned an error for '" + tool_name + "':\n" +
            (formatted_output.empty() ? SerializeJson(*response_result) : formatted_output) + "\n" +
            BuildArgumentHelp(tool_name, usage);
        last_error_ = result.error;
        return result;
    }

    result.success = true;
    result.output = formatted_output.empty() ? SerializeJson(*response_result) : formatted_output;
    session->runtime_error.clear();
    return result;
}

McpCallResult McpClient::CallHttpTool(const McpServerConfig& server, const std::string& tool_name,
                                      const std::string& arguments) const {
    McpCallResult result;
    auto& session = sessions_[server.name];
    if (session == nullptr) {
        session = std::make_unique<SessionState>();
    }

    std::string error;
    if (!EnsureHttpSessionReady(server, *session, error)) {
        result.error = error;
        last_error_ = result.error;
        return result;
    }

    std::string usage;
    std::string metadata_error;
    const auto tools = LoadToolsForServer(server, metadata_error);
    const McpTool* tool = FindToolByName(tools, tool_name);
    if (tool != nullptr) {
        usage = tool->usage;
    }

    JsonValue parsed_arguments;
    if (!ParseToolArgumentsForTool(arguments, tool, parsed_arguments, error)) {
        result.error = "Invalid MCP arguments for '" + tool_name + "': " + error + "\n" +
                       BuildArgumentHelp(tool_name, usage);
        last_error_ = result.error;
        return result;
    }

    JsonValue request = JsonValue::MakeObject();
    request.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    request.object_value["id"] = JsonValue::MakeNumber(session->next_request_id++);
    request.object_value["method"] = JsonValue::MakeString("tools/call");
    JsonValue params = JsonValue::MakeObject();
    params.object_value["name"] = JsonValue::MakeString(tool_name);
    params.object_value["arguments"] = std::move(parsed_arguments);
    request.object_value["params"] = std::move(params);

    JsonValue response;
    if (!SendHttpRequest(server, *session, std::move(request), response, error)) {
        session->runtime_error = error;
        result.error = error;
        last_error_ = result.error;
        return result;
    }

    const JsonValue* response_error = GetObjectField(response, "error");
    if (response_error != nullptr) {
        result.error = "MCP tool call failed for '" + tool_name +
                       "': " + FormatMcpProtocolError(*response_error) + "\n" +
                       BuildArgumentHelp(tool_name, usage);
        session->runtime_error = result.error;
        last_error_ = result.error;
        return result;
    }

    const JsonValue* response_result = GetObjectField(response, "result");
    if (response_result == nullptr || !response_result->IsObject()) {
        result.error =
            "MCP tool call failed for '" + tool_name + "': response is missing result object.";
        session->runtime_error = result.error;
        last_error_ = result.error;
        return result;
    }

    const bool is_error = GetBoolField(*response_result, "isError", false);
    const std::string formatted_output = FormatToolContent(*response_result);
    if (is_error) {
        result.error =
            "MCP tool returned an error for '" + tool_name + "':\n" +
            (formatted_output.empty() ? SerializeJson(*response_result) : formatted_output) + "\n" +
            BuildArgumentHelp(tool_name, usage);
        last_error_ = result.error;
        return result;
    }

    result.success = true;
    result.output = formatted_output.empty() ? SerializeJson(*response_result) : formatted_output;
    session->runtime_error.clear();
    return result;
}

}  // namespace devops::mcp
