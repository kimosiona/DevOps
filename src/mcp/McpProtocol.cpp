#include "McpProtocol.h"

#include <filesystem>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "McpArguments.h"

namespace devops::mcp::internal {
namespace {
constexpr char kMcpProtocolVersion[] = "2025-06-18";

std::string BuildFileUri(const std::filesystem::path& path) {
    std::string normalized = std::filesystem::absolute(path).generic_string();
#ifdef _WIN32
    if (normalized.size() >= 2 && normalized[1] == ':') {
        normalized = "/" + normalized;
    }
#endif
    return "file://" + normalized;
}

std::string JsonValueToString(const JsonValue& value) {
    if (value.IsString()) {
        return value.string_value;
    }
    if (value.IsNumber()) {
        std::ostringstream output;
        output << value.number_value;
        return output.str();
    }
    if (value.IsBool()) {
        return value.bool_value ? "true" : "false";
    }
    if (value.IsNull()) {
        return "null";
    }
    return SerializeJson(value);
}

JsonValue BuildRootsListResult() {
    JsonValue result = JsonValue::MakeObject();
    JsonValue roots = JsonValue::MakeArray();

    JsonValue root = JsonValue::MakeObject();
    const auto current = std::filesystem::current_path();
    root.object_value["uri"] = JsonValue::MakeString(BuildFileUri(current));
    root.object_value["name"] = JsonValue::MakeString(
        current.filename().string().empty() ? current.string() : current.filename().string());
    roots.array_value.push_back(std::move(root));

    result.object_value["roots"] = std::move(roots);
    return result;
}

bool SendServerResponse(McpClient::SessionState& session, const JsonValue& id_value,
                        const JsonValue& payload, bool success, std::string& error) {
    JsonValue message = JsonValue::MakeObject();
    message.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    message.object_value["id"] = id_value;

    if (success) {
        message.object_value["result"] = payload;
    } else {
        JsonValue error_object = JsonValue::MakeObject();
        error_object.object_value["code"] = JsonValue::MakeNumber(-32601);
        error_object.object_value["message"] = payload;
        message.object_value["error"] = std::move(error_object);
    }

    return WriteToServer(session, SerializeJson(message), error);
}

bool HandleServerInitiatedMessage(McpClient::SessionState& session, const JsonValue& message,
                                  std::string& error) {
    const JsonValue* method_value = GetObjectField(message, "method");
    if (method_value == nullptr || !method_value->IsString()) {
        return true;
    }

    const std::string method = method_value->string_value;
    const JsonValue* id_value = GetObjectField(message, "id");

    if (id_value == nullptr) {
        if (method == "notifications/tools/list_changed") {
            session.tools_loaded = false;
            session.cached_tools.clear();
        }
        return true;
    }

    if (method == "ping") {
        return SendServerResponse(session, *id_value, JsonValue::MakeObject(), true, error);
    }

    if (method == "roots/list") {
        return SendServerResponse(session, *id_value, BuildRootsListResult(), true, error);
    }

    return SendServerResponse(session, *id_value, JsonValue::MakeString("Method not supported."),
                              false, error);
}

}  // namespace

std::string FormatToolContent(const JsonValue& result) {
    const JsonValue* content = GetObjectField(result, "content");
    if (content == nullptr || !content->IsArray()) {
        return SerializeJson(result);
    }

    std::ostringstream output;
    bool first = true;
    for (const auto& item : content->array_value) {
        if (!first) {
            output << "\n";
        }
        first = false;

        const std::string item_type = GetStringField(item, "type");
        if (item_type == "text") {
            output << GetStringField(item, "text");
            continue;
        }

        const JsonValue* structured = GetObjectField(item, "structuredContent");
        if (structured != nullptr) {
            output << SerializeJson(*structured);
            continue;
        }

        output << SerializeJson(item);
    }

    return output.str();
}

std::string FormatMcpProtocolError(const JsonValue& error_object) {
    if (!error_object.IsObject()) {
        return SerializeJson(error_object);
    }

    std::ostringstream output;
    const JsonValue* message = GetObjectField(error_object, "message");
    if (message != nullptr && message->IsString()) {
        output << message->string_value;
    } else {
        output << SerializeJson(error_object);
    }

    const JsonValue* code = GetObjectField(error_object, "code");
    if (code != nullptr) {
        output << " (code=" << JsonValueToString(*code) << ")";
    }

    const JsonValue* data = GetObjectField(error_object, "data");
    if (data != nullptr && !data->IsNull()) {
        output << "\nData: " << SerializeJson(*data);
    }

    return output.str();
}

bool SendRequestAndWait(McpClient::SessionState& session, JsonValue request, JsonValue& response,
                        std::string& error) {
    const JsonValue* id_value = GetObjectField(request, "id");
    if (id_value == nullptr) {
        error = "MCP request is missing id.";
        return false;
    }

    const std::string request_id = JsonIdToKey(*id_value);
    if (request_id.empty()) {
        error = "Unsupported MCP request id.";
        return false;
    }

    if (!WriteToServer(session, SerializeJson(request), error)) {
        return false;
    }

    while (true) {
        std::string line;
        if (!ReadLineFromServer(session, line, error)) {
            return false;
        }

        JsonValue incoming;
        if (!ParseJsonDocument(line, incoming, error)) {
            error = "Failed to parse MCP server JSON message: " + error;
            return false;
        }

        const JsonValue* incoming_id = GetObjectField(incoming, "id");
        const std::string incoming_id_key = incoming_id == nullptr ? "" : JsonIdToKey(*incoming_id);
        if (!incoming_id_key.empty() && incoming_id_key == request_id &&
            (GetObjectField(incoming, "result") != nullptr ||
             GetObjectField(incoming, "error") != nullptr)) {
            response = std::move(incoming);
            return true;
        }

        if (!HandleServerInitiatedMessage(session, incoming, error)) {
            return false;
        }
    }
}

bool EnsureSessionReady(const McpServerConfig& server, McpClient::SessionState& session,
                        std::string& error) {
    if (session.initialized) {
        return true;
    }

    if (!session.launched && !LaunchStdioServer(server, session, error)) {
        session.runtime_error = error;
        return false;
    }

    JsonValue initialize_request = JsonValue::MakeObject();
    initialize_request.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    initialize_request.object_value["id"] = JsonValue::MakeNumber(session.next_request_id++);
    initialize_request.object_value["method"] = JsonValue::MakeString("initialize");

    JsonValue params = JsonValue::MakeObject();
    params.object_value["protocolVersion"] = JsonValue::MakeString(kMcpProtocolVersion);

    JsonValue capabilities = JsonValue::MakeObject();
    capabilities.object_value["roots"] = JsonValue::MakeObject();
    params.object_value["capabilities"] = std::move(capabilities);

    JsonValue client_info = JsonValue::MakeObject();
    client_info.object_value["name"] = JsonValue::MakeString("devops_app");
    client_info.object_value["version"] = JsonValue::MakeString("1.0.0");
    params.object_value["clientInfo"] = std::move(client_info);

    initialize_request.object_value["params"] = std::move(params);

    JsonValue initialize_response;
    if (!SendRequestAndWait(session, std::move(initialize_request), initialize_response, error)) {
        session.runtime_error = error;
        CloseSessionHandles(session);
        return false;
    }

    const JsonValue* error_field = GetObjectField(initialize_response, "error");
    if (error_field != nullptr) {
        session.runtime_error = "MCP initialize failed: " + SerializeJson(*error_field);
        error = session.runtime_error;
        CloseSessionHandles(session);
        return false;
    }

    const JsonValue* result = GetObjectField(initialize_response, "result");
    const std::string protocol_version =
        result == nullptr ? "" : GetStringField(*result, "protocolVersion");
    if (!protocol_version.empty()) {
        session.negotiated_protocol_version = protocol_version;
    }

    JsonValue initialized_notification = JsonValue::MakeObject();
    initialized_notification.object_value["jsonrpc"] = JsonValue::MakeString(kJsonRpcVersion);
    initialized_notification.object_value["method"] =
        JsonValue::MakeString("notifications/initialized");
    initialized_notification.object_value["params"] = JsonValue::MakeObject();

    if (!WriteToServer(session, SerializeJson(initialized_notification), error)) {
        session.runtime_error = error;
        CloseSessionHandles(session);
        return false;
    }

    session.initialized = true;
    session.runtime_error.clear();
    return true;
}

std::vector<McpTool> ParseToolsFromResponse(const JsonValue& response, std::string& error) {
    std::vector<McpTool> tools;
    const JsonValue* result = GetObjectField(response, "result");
    if (result == nullptr || !result->IsObject()) {
        error = "MCP tools/list response is missing result object.";
        return {};
    }

    const JsonValue* tools_field = GetObjectField(*result, "tools");
    if (tools_field == nullptr || !tools_field->IsArray()) {
        error = "MCP tools/list response is missing tools array.";
        return {};
    }

    for (const auto& tool : tools_field->array_value) {
        if (!tool.IsObject()) {
            continue;
        }

        McpTool parsed;
        parsed.name = GetStringField(tool, "name");
        parsed.description = GetStringField(tool, "description");

        const JsonValue* schema = GetObjectField(tool, "inputSchema");
        if (schema != nullptr) {
            parsed.input_schema = SerializeJson(*schema);
        }
        parsed.usage = BuildToolUsageFromSchema(parsed.name, schema);

        if (!parsed.name.empty()) {
            tools.push_back(std::move(parsed));
        }
    }

    return tools;
}

}  // namespace devops::mcp::internal
