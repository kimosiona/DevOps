#include "McpJson.h"

#include <cctype>
#include <cstdlib>
#include <ios>
#include <sstream>
#include <utility>

namespace devops::mcp::internal {

JsonValue JsonValue::MakeNull() {
    return {};
}

JsonValue JsonValue::MakeBool(bool value) {
    JsonValue json;
    json.type = JsonType::kBool;
    json.bool_value = value;
    return json;
}

JsonValue JsonValue::MakeNumber(double value) {
    JsonValue json;
    json.type = JsonType::kNumber;
    json.number_value = value;
    return json;
}

JsonValue JsonValue::MakeString(std::string value) {
    JsonValue json;
    json.type = JsonType::kString;
    json.string_value = std::move(value);
    return json;
}

JsonValue JsonValue::MakeObject() {
    JsonValue json;
    json.type = JsonType::kObject;
    return json;
}

JsonValue JsonValue::MakeArray() {
    JsonValue json;
    json.type = JsonType::kArray;
    return json;
}

bool JsonValue::IsNull() const {
    return type == JsonType::kNull;
}

bool JsonValue::IsBool() const {
    return type == JsonType::kBool;
}

bool JsonValue::IsNumber() const {
    return type == JsonType::kNumber;
}

bool JsonValue::IsString() const {
    return type == JsonType::kString;
}

bool JsonValue::IsObject() const {
    return type == JsonType::kObject;
}

bool JsonValue::IsArray() const {
    return type == JsonType::kArray;
}

namespace {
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

}  // namespace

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
                           const std::string& default_value) {
    const JsonValue* value = GetObjectField(object, field);
    if (value == nullptr || !value->IsString()) {
        return default_value;
    }

    return value->string_value;
}

bool GetBoolField(const JsonValue& object, const std::string& field, bool default_value) {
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

}  // namespace devops::mcp::internal
