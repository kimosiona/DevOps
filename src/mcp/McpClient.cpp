#include "mcp/McpClient.h"

#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <utility>

namespace {

std::string ExtractStringField(const std::string& object, const std::string& field) {
    const std::regex pattern("\"" + field + "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch match;
    if (std::regex_search(object, match, pattern)) {
        return match[1].str();
    }
    return "";
}

bool ExtractBoolField(const std::string& object, const std::string& field, bool default_value) {
    const std::regex pattern("\"" + field + R"("\s*:\s*(true|false))");
    std::smatch match;
    if (std::regex_search(object, match, pattern)) {
        return match[1].str() == "true";
    }
    return default_value;
}

}  // namespace

namespace devops::mcp {

McpClient::McpClient() { LoadConfig(); }

std::vector<McpTool> McpClient::ListTools() const {
    std::vector<McpTool> tools;

    for (const auto& server : servers_) {
        if (!server.enabled || !SupportsToolDiscovery(server)) {
            continue;
        }

        auto server_tools = BuildDemoTools(server);
        tools.insert(tools.end(), server_tools.begin(), server_tools.end());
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
    const auto resolution = ResolveTool(name);
    if (!resolution.success) {
        McpCallResult result;
        result.error = resolution.error;
        return result;
    }

    if (IsDemoServer(*resolution.server)) {
        return CallDemoTool(*resolution.server, resolution.tool_name, arguments);
    }

    McpCallResult result;
    result.error = "MCP server is configured but no runtime adapter is implemented yet: " +
                   resolution.server->name;
    return result;
}

const std::vector<McpServerConfig>& McpClient::ListServers() const { return servers_; }

const std::string& McpClient::LastError() const { return last_error_; }

bool McpClient::LoadConfig() {
    const std::vector<std::string> paths = {
        "config/mcp_servers.json",
        "../config/mcp_servers.json",
        "../../config/mcp_servers.json",
    };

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

    const std::string json((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    const std::regex server_pattern(R"server(\{[^{}]*"name"\s*:\s*"[^"]+"[^{}]*\})server");

    std::vector<McpServerConfig> loaded_servers;
    for (std::sregex_iterator iterator(json.begin(), json.end(), server_pattern);
         iterator != std::sregex_iterator(); ++iterator) {
        const std::string object = iterator->str();

        McpServerConfig server;
        server.name = ExtractStringField(object, "name");
        server.description = ExtractStringField(object, "description");
        server.transport = ExtractStringField(object, "transport");
        server.endpoint = ExtractStringField(object, "endpoint");
        server.command = ExtractStringField(object, "command");
        server.enabled = ExtractBoolField(object, "enabled", true);

        if (server.name.empty()) {
            continue;
        }

        if (server.transport.empty()) {
            server.transport = "mock";
        }

        loaded_servers.push_back(server);
    }

    if (loaded_servers.empty()) {
        return false;
    }

    servers_ = std::move(loaded_servers);
    last_error_.clear();
    return true;
}

void McpClient::LoadDefaultDemoServer() {
    servers_.clear();
    servers_.push_back(
        {"demo", "Built-in local MCP demo server.", "mock", "local://demo", "", true});
}

bool McpClient::IsDemoServer(const McpServerConfig& server) {
    return server.transport == "mock" || server.transport == "demo" ||
           server.endpoint == "local://demo";
}

bool McpClient::SupportsToolDiscovery(const McpServerConfig& server) { return IsDemoServer(server); }

std::string McpClient::BuildServerLocation(const McpServerConfig& server) {
    if (!server.command.empty()) {
        return server.command;
    }

    if (!server.endpoint.empty()) {
        return server.endpoint;
    }

    return "(not set)";
}

std::string McpClient::BuildServerStatus(const McpServerConfig& server) {
    if (!server.enabled) {
        return "disabled";
    }

    if (IsDemoServer(server)) {
        return "ready";
    }

    if (server.transport == "stdio") {
        return server.command.empty() ? "invalid" : "configured";
    }

    if (server.transport == "http" || server.transport == "https") {
        return server.endpoint.empty() ? "invalid" : "configured";
    }

    return "unknown";
}

std::string McpClient::BuildServerMessage(const McpServerConfig& server) {
    if (!server.enabled) {
        return "Server is disabled in config.";
    }

    if (IsDemoServer(server)) {
        return "Built-in demo server is ready for local MCP command flow.";
    }

    if (server.transport == "stdio") {
        if (server.command.empty()) {
            return "Missing stdio command in config.";
        }
        return "Configured stdio server. Runtime adapter is the next step.";
    }

    if (server.transport == "http" || server.transport == "https") {
        if (server.endpoint.empty()) {
            return "Missing endpoint in config.";
        }
        return "Configured remote endpoint. Runtime adapter is the next step.";
    }

    return "Unsupported transport: " + server.transport;
}

std::vector<McpTool> McpClient::BuildDemoTools(const McpServerConfig& server) const {
    return {
        {server.name + ".echo", "Return the provided text for MCP connectivity checks.",
         "mcp call " + server.name + ".echo <text>", server.name, R"({"type":"string"})"},
        {server.name + ".project_info", "Show basic information about this AI Coding Agent project.",
         "mcp call " + server.name + ".project_info", server.name, R"({"type":"object"})"},
    };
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
        if (!server.enabled || !IsDemoServer(server)) {
            continue;
        }

        if (tool_name == "echo" || tool_name == "project_info") {
            matches.push_back(&server);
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
        if (!IsDemoServer(*server)) {
            return {false, nullptr, "",
                    "MCP server is configured but not connected yet: " + server_name};
        }
        if (tool_name != "echo" && tool_name != "project_info") {
            return {false, nullptr, "", "Unknown MCP tool: " + requested_name};
        }

        return {true, server, tool_name, ""};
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

McpCallResult McpClient::CallDemoTool(const McpServerConfig& server,
                                      const std::string& tool_name,
                                      const std::string& arguments) const {
    McpCallResult result;

    if (tool_name == "echo") {
        result.success = true;
        result.output = "[" + server.name + "] MCP echo: " + arguments;
        return result;
    }

    if (tool_name == "project_info") {
        result.success = true;
        result.output = "MCP server: " + server.name + "\n"
                        "Transport: " + server.transport + "\n"
                        "Location: " + BuildServerLocation(server) + "\n"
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

}  // namespace devops::mcp
