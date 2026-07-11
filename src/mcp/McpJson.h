#pragma once

#include <map>
#include <string>
#include <vector>

namespace devops::mcp::internal {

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

    static JsonValue MakeNull();
    static JsonValue MakeBool(bool value);
    static JsonValue MakeNumber(double value);
    static JsonValue MakeString(std::string value);
    static JsonValue MakeObject();
    static JsonValue MakeArray();

    bool IsNull() const;
    bool IsBool() const;
    bool IsNumber() const;
    bool IsString() const;
    bool IsObject() const;
    bool IsArray() const;
};

bool ParseJsonDocument(const std::string& text, JsonValue& value, std::string& error);

std::string SerializeJson(const JsonValue& value);

const JsonValue* GetObjectField(const JsonValue& object, const std::string& field);

std::string GetStringField(const JsonValue& object, const std::string& field,
                           const std::string& default_value = "");

bool GetBoolField(const JsonValue& object, const std::string& field, bool default_value = false);

std::string JsonIdToKey(const JsonValue& id_value);

}  // namespace devops::mcp::internal
