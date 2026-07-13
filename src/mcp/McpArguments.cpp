#include "McpArguments.h"

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "mcp/McpClient.h"

namespace devops::mcp::internal {
namespace {

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\n\r\f\v");
    if (begin == std::string::npos) {
        return "";
    }
    const auto end = value.find_last_not_of(" \t\r\n\f\v");
    return value.substr(begin, end - begin + 1);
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

bool TryParseSinglePositionalArgument(const std::string& arguments, const McpTool* tool,
                                      JsonValue& parsed, std::string& error) {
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

}  // namespace

bool ParseToolArgumentsForTool(const std::string& arguments, const McpTool* tool, JsonValue& parsed,
                               std::string& error) {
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

}  // namespace devops::mcp::internal
