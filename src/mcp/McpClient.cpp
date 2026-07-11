#include "mcp/McpClient.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using namespace std::chrono_literals;

constexpr char kJsonRpcVersion[] = "2.0";
constexpr char kMcpProtocolVersion[] = "2025-06-18";
constexpr auto kIoPollInterval = std::chrono::milliseconds(20);
constexpr auto kRequestTimeout = std::chrono::milliseconds(30000);

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\n\r\f\v");
    if (begin == std::string::npos) {
        return "";
    }

    const auto end = value.find_last_not_of(" \t\n\r\f\v");
    return value.substr(begin, end - begin + 1);
}

std::string EscapeJsonString(const std::string& value) {
    std::ostringstream output;
    for (char ch : value) {
        switch (ch) {
            case '\\':
                output << "\\\\";
                break;
            case '"':
                output << "\\\"";
                break;
            case '\b':
                output << "\\b";
                break;
            case '\f':
                output << "\\f";
                break;
            case '\n':
                output << "\\n";
                break;
            case '\r':
                output << "\\r";
                break;
            case '\t':
                output << "\\t";
                break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    output << "\\u00";
                    const char* digits = "0123456789abcdef";
                    const unsigned char code = static_cast<unsigned char>(ch);
                    output << digits[(code >> 4) & 0x0f] << digits[code & 0x0f];
                } else {
                    output << ch;
                }
                break;
        }
    }

    return output.str();
}

enum class JsonType {
    kNull,
    kBool,
    kNumber,
    kString,
    kObject,
    kArray,
};

struct JsonValue {
    JsonType type = JsonType::kNull;
    bool bool_value = false;
    double number_value = 0.0;
    std::string string_value;
    std::map<std::string, JsonValue> object_value;
    std::vector<JsonValue> array_value;

    static JsonValue MakeNull() {
        return {};
    }

    static JsonValue MakeBool(bool value) {
        JsonValue json;
        json.type = JsonType::kBool;
        json.bool_value = value;
        return json;
    }

    static JsonValue MakeNumber(double value) {
        JsonValue json;
        json.type = JsonType::kNumber;
        json.number_value = value;
        return json;
    }

    static JsonValue MakeString(std::string value) {
        JsonValue json;
        json.type = JsonType::kString;
        json.string_value = std::move(value);
        return json;
    }

    static JsonValue MakeObject() {
        JsonValue json;
        json.type = JsonType::kObject;
        return json;
    }

    static JsonValue MakeArray() {
        JsonValue json;
        json.type = JsonType::kArray;
        return json;
    }

    bool IsNull() const {
        return type == JsonType::kNull;
    }
    bool IsBool() const {
        return type == JsonType::kBool;
    }
    bool IsNumber() const {
        return type == JsonType::kNumber;
    }
    bool IsString() const {
        return type == JsonType::kString;
    }
    bool IsObject() const {
        return type == JsonType::kObject;
    }
    bool IsArray() const {
        return type == JsonType::kArray;
    }
};

class JsonParser {
   public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    bool Parse(JsonValue& value, std::string& error) {
        SkipWhitespace();
        if (!ParseValue(value, error)) {
            return false;
        }

        SkipWhitespace();
        if (position_ != text_.size()) {
            error = "Unexpected trailing JSON content.";
            return false;
        }

        return true;
    }

   private:
    bool ParseValue(JsonValue& value, std::string& error) {
        if (position_ >= text_.size()) {
            error = "Unexpected end of JSON input.";
            return false;
        }

        const char current = text_[position_];
        if (current == '{') {
            return ParseObject(value, error);
        }
        if (current == '[') {
            return ParseArray(value, error);
        }
        if (current == '"') {
            std::string parsed;
            if (!ParseString(parsed, error)) {
                return false;
            }
            value = JsonValue::MakeString(parsed);
            return true;
        }
        if (current == 't') {
            return ParseKeyword("true", JsonValue::MakeBool(true), value, error);
        }
        if (current == 'f') {
            return ParseKeyword("false", JsonValue::MakeBool(false), value, error);
        }
        if (current == 'n') {
            return ParseKeyword("null", JsonValue::MakeNull(), value, error);
        }
        if (current == '-' || std::isdigit(static_cast<unsigned char>(current))) {
            return ParseNumber(value, error);
        }

        error = "Unsupported JSON token.";
        return false;
    }

    bool ParseObject(JsonValue& value, std::string& error) {
        value = JsonValue::MakeObject();
        ++position_;
        SkipWhitespace();

        if (position_ < text_.size() && text_[position_] == '}') {
            ++position_;
            return true;
        }

        while (position_ < text_.size()) {
            std::string key;
            if (!ParseString(key, error)) {
                return false;
            }

            SkipWhitespace();
            if (position_ >= text_.size() || text_[position_] != ':') {
                error = "Expected ':' in JSON object.";
                return false;
            }
            ++position_;

            SkipWhitespace();
            JsonValue item;
            if (!ParseValue(item, error)) {
                return false;
            }
            value.object_value[key] = std::move(item);

            SkipWhitespace();
            if (position_ >= text_.size()) {
                error = "Unexpected end of JSON object.";
                return false;
            }

            if (text_[position_] == '}') {
                ++position_;
                return true;
            }

            if (text_[position_] != ',') {
                error = "Expected ',' in JSON object.";
                return false;
            }
            ++position_;
            SkipWhitespace();
        }

        error = "Unexpected end of JSON object.";
        return false;
    }

    bool ParseArray(JsonValue& value, std::string& error) {
        value = JsonValue::MakeArray();
        ++position_;
        SkipWhitespace();

        if (position_ < text_.size() && text_[position_] == ']') {
            ++position_;
            return true;
        }

        while (position_ < text_.size()) {
            JsonValue item;
            if (!ParseValue(item, error)) {
                return false;
            }
            value.array_value.push_back(std::move(item));

            SkipWhitespace();
            if (position_ >= text_.size()) {
                error = "Unexpected end of JSON array.";
                return false;
            }

            if (text_[position_] == ']') {
                ++position_;
                return true;
            }

            if (text_[position_] != ',') {
                error = "Expected ',' in JSON array.";
                return false;
            }
            ++position_;
            SkipWhitespace();
        }

        error = "Unexpected end of JSON array.";
        return false;
    }

    bool ParseString(std::string& value, std::string& error) {
        if (position_ >= text_.size() || text_[position_] != '"') {
            error = "Expected JSON string.";
            return false;
        }

        ++position_;
        std::ostringstream output;

        while (position_ < text_.size()) {
            const char current = text_[position_++];
            if (current == '"') {
                value = output.str();
                return true;
            }

            if (current != '\\') {
                output << current;
                continue;
            }

            if (position_ >= text_.size()) {
                error = "Invalid JSON escape sequence.";
                return false;
            }

            const char escaped = text_[position_++];
            switch (escaped) {
                case '"':
                case '\\':
                case '/':
                    output << escaped;
                    break;
                case 'b':
                    output << '\b';
                    break;
                case 'f':
                    output << '\f';
                    break;
                case 'n':
                    output << '\n';
                    break;
                case 'r':
                    output << '\r';
                    break;
                case 't':
                    output << '\t';
                    break;
                case 'u': {
                    if (position_ + 4 > text_.size()) {
                        error = "Invalid unicode escape in JSON string.";
                        return false;
                    }

                    const std::string hex = text_.substr(position_, 4);
                    position_ += 4;
                    char* end = nullptr;
                    const long code = std::strtol(hex.c_str(), &end, 16);
                    if (end == nullptr || *end != '\0') {
                        error = "Invalid unicode escape in JSON string.";
                        return false;
                    }

                    if (code < 0x80) {
                        output << static_cast<char>(code);
                    } else {
                        output << '?';
                    }
                    break;
                }
                default:
                    error = "Unsupported JSON escape sequence.";
                    return false;
            }
        }

        error = "Unterminated JSON string.";
        return false;
    }

    bool ParseNumber(JsonValue& value, std::string& error) {
        const std::size_t start = position_;
        if (text_[position_] == '-') {
            ++position_;
        }

        while (position_ < text_.size() &&
               std::isdigit(static_cast<unsigned char>(text_[position_]))) {
            ++position_;
        }

        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            while (position_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }

        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            while (position_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }

        const std::string number_text = text_.substr(start, position_ - start);
        char* end = nullptr;
        const double number = std::strtod(number_text.c_str(), &end);
        if (end == nullptr || *end != '\0') {
            error = "Invalid JSON number.";
            return false;
        }

        value = JsonValue::MakeNumber(number);
        return true;
    }

    bool ParseKeyword(const std::string& keyword, const JsonValue& matched_value, JsonValue& value,
                      std::string& error) {
        if (text_.compare(position_, keyword.size(), keyword) != 0) {
            error = "Invalid JSON keyword.";
            return false;
        }

        position_ += keyword.size();
        value = matched_value;
        return true;
    }

    void SkipWhitespace() {
        while (position_ < text_.size() &&
               std::isspace(static_cast<unsigned char>(text_[position_]))) {
            ++position_;
        }
    }

    const std::string& text_;
    std::size_t position_ = 0;
};

std::string SerializeJson(const JsonValue& value) {
    switch (value.type) {
        case JsonType::kNull:
            return "null";
        case JsonType::kBool:
            return value.bool_value ? "true" : "false";
        case JsonType::kNumber: {
            std::ostringstream output;
            output << value.number_value;
            return output.str();
        }
        case JsonType::kString:
            return "\"" + EscapeJsonString(value.string_value) + "\"";
        case JsonType::kObject: {
            std::ostringstream output;
            output << "{";
            bool first = true;
            for (const auto& [key, item] : value.object_value) {
                if (!first) {
                    output << ",";
                }
                first = false;
                output << "\"" << EscapeJsonString(key) << "\":" << SerializeJson(item);
            }
            output << "}";
            return output.str();
        }
        case JsonType::kArray: {
            std::ostringstream output;
            output << "[";
            for (std::size_t index = 0; index < value.array_value.size(); ++index) {
                if (index > 0) {
                    output << ",";
                }
                output << SerializeJson(value.array_value[index]);
            }
            output << "]";
            return output.str();
        }
    }

    return "null";
}

const JsonValue* GetObjectField(const JsonValue& object, const std::string& field) {
    if (!object.IsObject()) {
        return nullptr;
    }

    const auto iterator = object.object_value.find(field);
    if (iterator == object.object_value.end()) {
        return nullptr;
    }

    return &iterator->second;
}

std::string GetStringField(const JsonValue& object, const std::string& field,
                           const std::string& default_value = "") {
    const JsonValue* value = GetObjectField(object, field);
    if (value == nullptr || !value->IsString()) {
        return default_value;
    }

    return value->string_value;
}

bool GetBoolField(const JsonValue& object, const std::string& field, bool default_value = false) {
    const JsonValue* value = GetObjectField(object, field);
    if (value == nullptr || !value->IsBool()) {
        return default_value;
    }

    return value->bool_value;
}

std::string JsonIdToKey(const JsonValue& id_value) {
    if (id_value.IsString()) {
        return "s:" + id_value.string_value;
    }
    if (id_value.IsNumber()) {
        std::ostringstream output;
        output << "n:" << id_value.number_value;
        return output.str();
    }
    return "";
}

bool ParseJsonDocument(const std::string& text, JsonValue& value, std::string& error) {
    JsonParser parser(text);
    return parser.Parse(value, error);
}

bool TryParseLooseScalar(const std::string& text, JsonValue& value) {
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) {
        value = JsonValue::MakeString("");
        return true;
    }

    if (trimmed == "true") {
        value = JsonValue::MakeBool(true);
        return true;
    }
    if (trimmed == "false") {
        value = JsonValue::MakeBool(false);
        return true;
    }
    if (trimmed == "null") {
        value = JsonValue::MakeNull();
        return true;
    }
    if ((trimmed.front() == '{' && trimmed.back() == '}') ||
        (trimmed.front() == '[' && trimmed.back() == ']')) {
        std::string error;
        return ParseJsonDocument(trimmed, value, error);
    }

    char* end = nullptr;
    const double number = std::strtod(trimmed.c_str(), &end);
    if (end != nullptr && *end == '\0') {
        value = JsonValue::MakeNumber(number);
        return true;
    }

    value = JsonValue::MakeString(trimmed);
    return true;
}

std::vector<std::string> TokenizeKeyValueArguments(const std::string& arguments,
                                                   std::string& error) {
    std::vector<std::string> tokens;
    std::string current;
    bool in_quotes = false;
    char quote = '\0';

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const char ch = arguments[index];

        if (in_quotes) {
            current.push_back(ch);
            if (ch == quote && (index == 0 || arguments[index - 1] != '\\')) {
                in_quotes = false;
                quote = '\0';
            }
            continue;
        }

        if (ch == '"' || ch == '\'') {
            in_quotes = true;
            quote = ch;
            current.push_back(ch);
            continue;
        }

        if (std::isspace(static_cast<unsigned char>(ch))) {
            if (!current.empty()) {
                tokens.push_back(current);
                current.clear();
            }
            continue;
        }

        current.push_back(ch);
    }

    if (in_quotes) {
        error = "Unterminated quoted MCP argument.";
        return {};
    }

    if (!current.empty()) {
        tokens.push_back(current);
    }

    return tokens;
}

std::string StripMatchingQuotes(const std::string& value) {
    if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') ||
                              (value.front() == '\'' && value.back() == '\''))) {
        return value.substr(1, value.size() - 2);
    }
    return value;
}

bool ParseToolArguments(const std::string& arguments, JsonValue& parsed, std::string& error) {
    const std::string trimmed = Trim(arguments);
    if (trimmed.empty()) {
        parsed = JsonValue::MakeObject();
        return true;
    }

    if (trimmed.front() == '{') {
        if (!ParseJsonDocument(trimmed, parsed, error)) {
            return false;
        }
        if (!parsed.IsObject()) {
            error = "MCP tool arguments must be a JSON object.";
            return false;
        }
        return true;
    }

    parsed = JsonValue::MakeObject();
    const auto tokens = TokenizeKeyValueArguments(trimmed, error);
    if (!error.empty()) {
        return false;
    }

    if (tokens.empty()) {
        return true;
    }

    for (const auto& token : tokens) {
        const auto equals = token.find('=');
        if (equals == std::string::npos || equals == 0) {
            error = "MCP tool arguments must use key=value or raw JSON object syntax.";
            return false;
        }

        const std::string key = token.substr(0, equals);
        const std::string raw_value = StripMatchingQuotes(token.substr(equals + 1));

        JsonValue value;
        if (!TryParseLooseScalar(raw_value, value)) {
            error = "Failed to parse MCP argument value: " + key;
            return false;
        }
        parsed.object_value[key] = std::move(value);
    }

    return true;
}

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

std::string BuildExampleValue(const std::string& key, const JsonValue& schema) {
    const std::string type = GetStringField(schema, "type");
    if (key == "path") {
        return "README.md";
    }
    if (key == "paths") {
        return "[\"README.md\",\"CMakeLists.txt\"]";
    }
    if (key == "pattern") {
        return "*.cpp";
    }
    if (key == "content") {
        return "\"hello\"";
    }
    if (key == "edits") {
        return "[{\"oldText\":\"old\",\"newText\":\"new\"}]";
    }
    if (type == "array") {
        return "[]";
    }
    if (type == "object") {
        return "{}";
    }
    if (type == "boolean") {
        return "true";
    }
    if (type == "number" || type == "integer") {
        return "1";
    }
    return "<value>";
}

std::vector<std::string> ExtractRequiredFields(const JsonValue& schema) {
    std::vector<std::string> fields;
    const JsonValue* required = GetObjectField(schema, "required");
    if (required == nullptr || !required->IsArray()) {
        return fields;
    }

    for (const auto& field : required->array_value) {
        if (field.IsString()) {
            fields.push_back(field.string_value);
        }
    }
    return fields;
}

bool TryParseSinglePositionalArgument(const std::string& arguments,
                                      const devops::mcp::McpTool* tool, JsonValue& parsed,
                                      std::string& error) {
    if (tool == nullptr || tool->input_schema.empty()) {
        return false;
    }

    std::string token_error;
    const auto tokens = TokenizeKeyValueArguments(Trim(arguments), token_error);
    if (!token_error.empty() || tokens.size() != 1 ||
        tokens.front().find('=') != std::string::npos) {
        return false;
    }

    JsonValue schema;
    std::string schema_error;
    if (!ParseJsonDocument(tool->input_schema, schema, schema_error) || !schema.IsObject()) {
        return false;
    }

    const auto required_fields = ExtractRequiredFields(schema);
    if (required_fields.size() != 1) {
        return false;
    }

    const std::string field = required_fields.front();
    const JsonValue* properties = GetObjectField(schema, "properties");
    const JsonValue* property_schema =
        properties == nullptr ? nullptr : GetObjectField(*properties, field);
    const std::string property_type =
        property_schema == nullptr ? "" : GetStringField(*property_schema, "type");

    JsonValue value;
    const std::string raw_value = StripMatchingQuotes(tokens.front());
    if (property_type == "array" &&
        !(raw_value.size() >= 2 && raw_value.front() == '[' && raw_value.back() == ']')) {
        value = JsonValue::MakeArray();
        value.array_value.push_back(JsonValue::MakeString(raw_value));
    } else if (!TryParseLooseScalar(raw_value, value)) {
        error = "Failed to parse MCP positional argument.";
        return false;
    }

    parsed = JsonValue::MakeObject();
    parsed.object_value[field] = std::move(value);
    error.clear();
    return true;
}

bool ParseToolArgumentsForTool(const std::string& arguments, const devops::mcp::McpTool* tool,
                               JsonValue& parsed, std::string& error) {
    if (ParseToolArguments(arguments, parsed, error)) {
        return true;
    }

    const std::string strict_error = error;
    if (TryParseSinglePositionalArgument(arguments, tool, parsed, error)) {
        return true;
    }

    error = strict_error;
    return false;
}

std::string BuildToolUsageFromSchema(const std::string& tool_name, const JsonValue* schema) {
    std::ostringstream usage;
    usage << "mcp call " << tool_name;
    if (schema == nullptr || !schema->IsObject()) {
        return usage.str();
    }

    const JsonValue* properties = GetObjectField(*schema, "properties");
    if (properties == nullptr || !properties->IsObject() || properties->object_value.empty()) {
        return usage.str();
    }

    std::vector<std::string> fields = ExtractRequiredFields(*schema);
    if (fields.empty()) {
        fields.push_back(properties->object_value.begin()->first);
    }

    for (const auto& field : fields) {
        const JsonValue* property_schema = GetObjectField(*properties, field);
        usage << " " << field << "="
              << BuildExampleValue(field, property_schema == nullptr ? JsonValue::MakeObject()
                                                                     : *property_schema);
    }

    return usage.str();
}

std::string BuildArgumentHelp(const std::string& tool_name, const std::string& usage) {
    std::ostringstream help;
    help << "Usage: " << (usage.empty() ? "mcp call " + tool_name + " key=value" : usage) << "\n";
    help << "Arguments can be key=value pairs or one JSON object, for example:\n";
    help << "  mcp call " << tool_name << " path=README.md\n";
    help << "  mcp call " << tool_name << " {\"path\":\"README.md\"}";
    return help.str();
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

const devops::mcp::McpTool* FindToolByName(const std::vector<devops::mcp::McpTool>& tools,
                                           const std::string& name) {
    for (const auto& tool : tools) {
        if (tool.name == name) {
            return &tool;
        }
    }
    return nullptr;
}

std::string BuildFileUri(const std::filesystem::path& path) {
    std::string normalized = std::filesystem::absolute(path).generic_string();
#ifdef _WIN32
    if (normalized.size() >= 2 && normalized[1] == ':') {
        normalized = "/" + normalized;
    }
#endif
    return "file://" + normalized;
}

}  // namespace

namespace devops::mcp {

struct McpClient::SessionState {
    bool launched = false;
    bool initialized = false;
    bool tools_loaded = false;
    int next_request_id = 1;
    std::string negotiated_protocol_version = kMcpProtocolVersion;
    std::string pending_stdout;
    std::string pending_stderr;
    std::string runtime_error;
    std::vector<McpTool> cached_tools;

#ifdef _WIN32
    HANDLE process_handle = nullptr;
    HANDLE thread_handle = nullptr;
    HANDLE stdin_write = nullptr;
    HANDLE stdout_read = nullptr;
    HANDLE stderr_read = nullptr;
#else
    pid_t process_id = -1;
    int stdin_write = -1;
    int stdout_read = -1;
    int stderr_read = -1;
#endif
};

namespace {

void CloseSessionHandles(McpClient::SessionState& session) {
#ifdef _WIN32
    if (session.stdin_write != nullptr) {
        CloseHandle(session.stdin_write);
        session.stdin_write = nullptr;
    }
    if (session.stdout_read != nullptr) {
        CloseHandle(session.stdout_read);
        session.stdout_read = nullptr;
    }
    if (session.stderr_read != nullptr) {
        CloseHandle(session.stderr_read);
        session.stderr_read = nullptr;
    }
    if (session.thread_handle != nullptr) {
        CloseHandle(session.thread_handle);
        session.thread_handle = nullptr;
    }
    if (session.process_handle != nullptr) {
        const DWORD wait_result = WaitForSingleObject(session.process_handle, 1000);
        if (wait_result == WAIT_TIMEOUT) {
            TerminateProcess(session.process_handle, 1);
            WaitForSingleObject(session.process_handle, INFINITE);
        }
        CloseHandle(session.process_handle);
        session.process_handle = nullptr;
    }
#else
    if (session.stdin_write != -1) {
        close(session.stdin_write);
        session.stdin_write = -1;
    }
    if (session.stdout_read != -1) {
        close(session.stdout_read);
        session.stdout_read = -1;
    }
    if (session.stderr_read != -1) {
        close(session.stderr_read);
        session.stderr_read = -1;
    }
    if (session.process_id > 0) {
        int status = 0;
        if (waitpid(session.process_id, &status, WNOHANG) == 0) {
            kill(session.process_id, SIGTERM);
            std::this_thread::sleep_for(100ms);
            if (waitpid(session.process_id, &status, WNOHANG) == 0) {
                kill(session.process_id, SIGKILL);
                waitpid(session.process_id, &status, 0);
            }
        }
        session.process_id = -1;
    }
#endif

    session.launched = false;
    session.initialized = false;
    session.tools_loaded = false;
    session.cached_tools.clear();
    session.pending_stdout.clear();
    session.pending_stderr.clear();
}

bool LaunchStdioServer(const McpServerConfig& server, McpClient::SessionState& session,
                       std::string& error) {
    if (server.command.empty()) {
        error = "Missing stdio command in config.";
        return false;
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES security_attributes;
    security_attributes.nLength = sizeof(SECURITY_ATTRIBUTES);
    security_attributes.bInheritHandle = TRUE;
    security_attributes.lpSecurityDescriptor = nullptr;

    HANDLE child_stdout_read = nullptr;
    HANDLE child_stdout_write = nullptr;
    HANDLE child_stdin_read = nullptr;
    HANDLE child_stdin_write = nullptr;
    HANDLE child_stderr_read = nullptr;
    HANDLE child_stderr_write = nullptr;

    if (!CreatePipe(&child_stdout_read, &child_stdout_write, &security_attributes, 0)) {
        error = "Failed to create MCP stdout pipe.";
        return false;
    }
    if (!CreatePipe(&child_stdin_read, &child_stdin_write, &security_attributes, 0)) {
        CloseHandle(child_stdout_read);
        CloseHandle(child_stdout_write);
        error = "Failed to create MCP stdin pipe.";
        return false;
    }
    if (!CreatePipe(&child_stderr_read, &child_stderr_write, &security_attributes, 0)) {
        CloseHandle(child_stdout_read);
        CloseHandle(child_stdout_write);
        CloseHandle(child_stdin_read);
        CloseHandle(child_stdin_write);
        error = "Failed to create MCP stderr pipe.";
        return false;
    }

    SetHandleInformation(child_stdout_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(child_stdin_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(child_stderr_read, HANDLE_FLAG_INHERIT, 0);

    std::string command_line = "cmd.exe /c " + server.command;
    std::string working_directory = std::filesystem::current_path().string();

    STARTUPINFOA startup_info;
    PROCESS_INFORMATION process_info;
    ZeroMemory(&startup_info, sizeof(startup_info));
    ZeroMemory(&process_info, sizeof(process_info));

    startup_info.cb = sizeof(startup_info);
    startup_info.dwFlags = STARTF_USESTDHANDLES;
    startup_info.hStdInput = child_stdin_read;
    startup_info.hStdOutput = child_stdout_write;
    startup_info.hStdError = child_stderr_write;

    const BOOL created =
        CreateProcessA(nullptr, command_line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                       nullptr, working_directory.c_str(), &startup_info, &process_info);
    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();

    CloseHandle(child_stdin_read);
    CloseHandle(child_stdout_write);
    CloseHandle(child_stderr_write);

    if (!created) {
        CloseHandle(child_stdout_read);
        CloseHandle(child_stdin_write);
        CloseHandle(child_stderr_read);
        error = "Failed to launch MCP stdio server: " + std::to_string(create_error);
        return false;
    }

    session.process_handle = process_info.hProcess;
    session.thread_handle = process_info.hThread;
    session.stdin_write = child_stdin_write;
    session.stdout_read = child_stdout_read;
    session.stderr_read = child_stderr_read;
#else
    int stdin_pipe[2];
    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdin_pipe) == -1) {
        error = "Failed to create MCP stdin pipe.";
        return false;
    }
    if (pipe(stdout_pipe) == -1) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        error = "Failed to create MCP stdout pipe.";
        return false;
    }
    if (pipe(stderr_pipe) == -1) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        error = "Failed to create MCP stderr pipe.";
        return false;
    }

    const pid_t pid = fork();
    if (pid == -1) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[0]);
        close(stderr_pipe[1]);
        error = "Failed to fork MCP stdio server.";
        return false;
    }

    if (pid == 0) {
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);

        dup2(stdin_pipe[0], STDIN_FILENO);
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);

        close(stdin_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

        execl("/bin/sh", "sh", "-c", server.command.c_str(), nullptr);
        _exit(127);
    }

    close(stdin_pipe[0]);
    close(stdout_pipe[1]);
    close(stderr_pipe[1]);

    session.process_id = pid;
    session.stdin_write = stdin_pipe[1];
    session.stdout_read = stdout_pipe[0];
    session.stderr_read = stderr_pipe[0];
    signal(SIGPIPE, SIG_IGN);
#endif

    session.launched = true;
    session.runtime_error.clear();
    session.pending_stdout.clear();
    session.pending_stderr.clear();
    session.tools_loaded = false;
    session.cached_tools.clear();
    return true;
}

void AppendCapturedStderr(McpClient::SessionState& session, const char* data, std::size_t size) {
    constexpr std::size_t kMaxCapturedStderr = 16 * 1024;
    session.pending_stderr.append(data, size);
    if (session.pending_stderr.size() > kMaxCapturedStderr) {
        session.pending_stderr.erase(0, session.pending_stderr.size() - kMaxCapturedStderr);
    }
}

void DrainAvailableStderr(McpClient::SessionState& session) {
#ifdef _WIN32
    if (session.stderr_read == nullptr) {
        return;
    }

    while (true) {
        DWORD available = 0;
        if (!PeekNamedPipe(session.stderr_read, nullptr, 0, nullptr, &available, nullptr) ||
            available == 0) {
            return;
        }

        char buffer[512];
        DWORD bytes_read = 0;
        const DWORD requested = std::min<DWORD>(available, sizeof(buffer));
        if (!ReadFile(session.stderr_read, buffer, requested, &bytes_read, nullptr) ||
            bytes_read == 0) {
            return;
        }
        AppendCapturedStderr(session, buffer, bytes_read);
    }
#else
    if (session.stderr_read == -1) {
        return;
    }

    while (true) {
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(session.stderr_read, &read_set);
        timeval timeout{0, 0};
        const int ready = select(session.stderr_read + 1, &read_set, nullptr, nullptr, &timeout);
        if (ready <= 0) {
            return;
        }

        char buffer[512];
        const ssize_t bytes_read = read(session.stderr_read, buffer, sizeof(buffer));
        if (bytes_read > 0) {
            AppendCapturedStderr(session, buffer, static_cast<std::size_t>(bytes_read));
            continue;
        }
        if (bytes_read == 0) {
            close(session.stderr_read);
            session.stderr_read = -1;
        }
        return;
    }
#endif
}

void AppendServerStderrToError(McpClient::SessionState& session, std::string& error) {
    DrainAvailableStderr(session);
    const std::string stderr_output = Trim(session.pending_stderr);
    if (!stderr_output.empty()) {
        error += "\nMCP server stderr:\n" + stderr_output;
    }
}

bool WriteToServer(McpClient::SessionState& session, const std::string& message,
                   std::string& error) {
    std::string line = message;
    if (line.find('\n') != std::string::npos) {
        error = "MCP JSON message must not contain embedded newlines.";
        return false;
    }
    line.push_back('\n');

#ifdef _WIN32
    DWORD total_written = 0;
    while (total_written < line.size()) {
        DWORD bytes_written = 0;
        if (!WriteFile(session.stdin_write, line.data() + total_written,
                       static_cast<DWORD>(line.size() - total_written), &bytes_written, nullptr)) {
            error = "Failed to write to MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        total_written += bytes_written;
    }
#else
    std::size_t total_written = 0;
    while (total_written < line.size()) {
        const ssize_t bytes_written =
            write(session.stdin_write, line.data() + total_written, line.size() - total_written);
        if (bytes_written <= 0) {
            error = "Failed to write to MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        total_written += static_cast<std::size_t>(bytes_written);
    }
#endif

    return true;
}

bool ReadLineFromServer(McpClient::SessionState& session, std::string& line, std::string& error) {
    const auto deadline = std::chrono::steady_clock::now() + kRequestTimeout;

    while (std::chrono::steady_clock::now() < deadline) {
        const auto newline = session.pending_stdout.find('\n');
        if (newline != std::string::npos) {
            line = session.pending_stdout.substr(0, newline);
            session.pending_stdout.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            return true;
        }

#ifdef _WIN32
        DrainAvailableStderr(session);
        DWORD available = 0;
        if (!PeekNamedPipe(session.stdout_read, nullptr, 0, nullptr, &available, nullptr)) {
            if (!session.pending_stdout.empty()) {
                line = session.pending_stdout;
                session.pending_stdout.clear();
                return true;
            }
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }

        if (available == 0) {
            std::this_thread::sleep_for(kIoPollInterval);
            continue;
        }

        std::string buffer;
        buffer.resize(available);
        DWORD bytes_read = 0;
        if (!ReadFile(session.stdout_read, buffer.data(), available, &bytes_read, nullptr)) {
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        session.pending_stdout.append(buffer.data(), bytes_read);
#else
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(session.stdout_read, &read_set);
        if (session.stderr_read != -1) {
            FD_SET(session.stderr_read, &read_set);
        }

        timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = static_cast<suseconds_t>(kIoPollInterval.count() * 1000);

        const int highest_fd = session.stderr_read == -1
                                   ? session.stdout_read
                                   : std::max(session.stdout_read, session.stderr_read);
        const int ready = select(highest_fd + 1, &read_set, nullptr, nullptr, &timeout);
        if (ready < 0) {
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        if (ready == 0) {
            continue;
        }
        if (session.stderr_read != -1 && FD_ISSET(session.stderr_read, &read_set)) {
            DrainAvailableStderr(session);
        }
        if (!FD_ISSET(session.stdout_read, &read_set)) {
            continue;
        }

        char buffer[512];
        const ssize_t bytes_read = read(session.stdout_read, buffer, sizeof(buffer));
        if (bytes_read < 0) {
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        if (bytes_read == 0) {
            if (!session.pending_stdout.empty()) {
                line = session.pending_stdout;
                session.pending_stdout.clear();
                return true;
            }
            error = "MCP stdio server closed the output pipe.";
            AppendServerStderrToError(session, error);
            return false;
        }
        session.pending_stdout.append(buffer, static_cast<std::size_t>(bytes_read));
#endif
    }

    error = "Timed out while waiting for MCP server response.";
    AppendServerStderrToError(session, error);
    return false;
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

}  // namespace

McpClient::McpClient() {
    LoadConfig();
}

McpClient::McpClient(const std::string& config_path) {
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
        {"demo", "Built-in local MCP demo server.", "mock", "local://demo", "", true});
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
    return IsDemoServer(server) || server.transport == "stdio";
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

    if (server.transport == "http" || server.transport == "https") {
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

    if (server.transport == "http" || server.transport == "https") {
        if (server.endpoint.empty()) {
            return "Missing endpoint in config.";
        }
        return "Configured remote endpoint. HTTP MCP transport is not implemented yet.";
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

}  // namespace devops::mcp
