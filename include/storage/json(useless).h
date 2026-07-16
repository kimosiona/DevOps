// ============================================================
// nlohmann/json 精简版 - 仅包含核心功能
// 完整版请访问: https://github.com/nlohmann/json
// ============================================================

#pragma once

#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace nlohmann {

class json {
   public:
    enum class value_t { null, object, array, string, boolean, number_integer, number_float };

    // ============ 构造函数 ============
    json() : type_(value_t::null) {}
    json(const std::string& v) : type_(value_t::string), string_value_(v) {}
    json(const char* v) : type_(value_t::string), string_value_(v) {}
    json(int v) : type_(value_t::number_integer), int_value_(v) {}
    json(double v) : type_(value_t::number_float), float_value_(v) {}
    json(bool v) : type_(value_t::boolean), bool_value_(v) {}

    template <typename T>
    json(const std::vector<T>& v) : type_(value_t::array) {
        for (const auto& item : v) {
            array_value_.push_back(json(item));
        }
    }

    // ============ 工厂函数 ============
    static json object() {
        json j;
        j.type_ = value_t::object;
        return j;
    }

    static json array() {
        json j;
        j.type_ = value_t::array;
        return j;
    }

    // ============ 类型判断 ============
    value_t type() const {
        return type_;
    }
    bool is_null() const {
        return type_ == value_t::null;
    }
    bool is_object() const {
        return type_ == value_t::object;
    }
    bool is_array() const {
        return type_ == value_t::array;
    }
    bool is_string() const {
        return type_ == value_t::string;
    }
    bool is_number() const {
        return type_ == value_t::number_integer || type_ == value_t::number_float;
    }
    bool is_boolean() const {
        return type_ == value_t::boolean;
    }

    // ============ 值获取 ============
    std::string get_string() const {
        if (type_ != value_t::string) throw std::runtime_error("not a string");
        return string_value_;
    }

    int get_int() const {
        if (type_ != value_t::number_integer) throw std::runtime_error("not an integer");
        return int_value_;
    }

    double get_double() const {
        if (type_ == value_t::number_integer) return static_cast<double>(int_value_);
        if (type_ == value_t::number_float) return float_value_;
        throw std::runtime_error("not a number");
    }

    bool get_bool() const {
        if (type_ != value_t::boolean) throw std::runtime_error("not a boolean");
        return bool_value_;
    }

    // ============ 对象操作 ============
    json& operator[](const std::string& key) {
        if (type_ == value_t::null) {
            type_ = value_t::object;
        }
        if (type_ != value_t::object) {
            throw std::runtime_error("not an object");
        }
        return object_value_[key];
    }

    const json& operator[](const std::string& key) const {
        if (type_ != value_t::object) throw std::runtime_error("not an object");
        auto it = object_value_.find(key);
        if (it == object_value_.end()) throw std::runtime_error("key not found: " + key);
        return it->second;
    }

    bool contains(const std::string& key) const {
        if (type_ != value_t::object) return false;
        return object_value_.find(key) != object_value_.end();
    }

    template <typename T>
    T value(const std::string& key, const T& default_value) const {
        if (!contains(key)) return default_value;
        try {
            const json& val = (*this)[key];
            if constexpr (std::is_same_v<T, std::string>) {
                return val.get_string();
            } else if constexpr (std::is_same_v<T, int>) {
                return val.get_int();
            } else if constexpr (std::is_same_v<T, double>) {
                return val.get_double();
            } else if constexpr (std::is_same_v<T, bool>) {
                return val.get_bool();
            } else {
                return default_value;
            }
        } catch (...) {
            return default_value;
        }
    }

    // ============ 数组操作 ============
    void push_back(const json& val) {
        if (type_ == value_t::null) {
            type_ = value_t::array;
        }
        if (type_ != value_t::array) throw std::runtime_error("not an array");
        array_value_.push_back(val);
    }

    size_t size() const {
        if (type_ == value_t::array) return array_value_.size();
        if (type_ == value_t::object) return object_value_.size();
        return 0;
    }

    json& operator[](size_t index) {
        if (type_ != value_t::array) throw std::runtime_error("not an array");
        if (index >= array_value_.size()) throw std::runtime_error("index out of range");
        return array_value_[index];
    }

    const json& operator[](size_t index) const {
        if (type_ != value_t::array) throw std::runtime_error("not an array");
        if (index >= array_value_.size()) throw std::runtime_error("index out of range");
        return array_value_[index];
    }

    // ============ 序列化 ============
    std::string dump(int indent = -1) const {
        std::ostringstream ss;
        serialize(ss, indent, 0);
        return ss.str();
    }

    // ============ 反序列化 ============
    static json parse(const std::string& str) {
        json result;
        size_t pos = 0;
        parse_value(str, pos, result);
        return result;
    }

   private:
    value_t type_ = value_t::null;
    std::string string_value_;
    int int_value_ = 0;
    double float_value_ = 0.0;
    bool bool_value_ = false;
    std::map<std::string, json> object_value_;
    std::vector<json> array_value_;

    void serialize(std::ostringstream& ss, int indent, int current_indent) const {
        if (indent >= 0) {
            for (int i = 0; i < current_indent; ++i) ss << ' ';
        }

        switch (type_) {
            case value_t::null:
                ss << "null";
                break;
            case value_t::string:
                ss << '"' << escape_string(string_value_) << '"';
                break;
            case value_t::number_integer:
                ss << int_value_;
                break;
            case value_t::number_float:
                ss << float_value_;
                break;
            case value_t::boolean:
                ss << (bool_value_ ? "true" : "false");
                break;
            case value_t::array: {
                ss << '[';
                if (indent >= 0) ss << '\n';
                for (size_t i = 0; i < array_value_.size(); ++i) {
                    if (i > 0) {
                        ss << ',';
                        if (indent >= 0) ss << '\n';
                    }
                    array_value_[i].serialize(ss, indent, current_indent + 2);
                }
                if (indent >= 0) ss << '\n';
                if (indent >= 0)
                    for (int i = 0; i < current_indent; ++i) ss << ' ';
                ss << ']';
                break;
            }
            case value_t::object: {
                ss << '{';
                bool first = true;
                for (const auto& pair : object_value_) {
                    if (!first) {
                        ss << ',';
                        if (indent >= 0) ss << '\n';
                    }
                    first = false;
                    if (indent >= 0)
                        for (int i = 0; i < current_indent + 2; ++i) ss << ' ';
                    ss << '"' << escape_string(pair.first) << "\":";
                    if (indent >= 0) ss << ' ';
                    pair.second.serialize(ss, indent, current_indent + 2);
                }
                if (indent >= 0) ss << '\n';
                if (indent >= 0)
                    for (int i = 0; i < current_indent; ++i) ss << ' ';
                ss << '}';
                break;
            }
        }
    }

    static std::string escape_string(const std::string& s) {
        std::ostringstream ss;
        for (char c : s) {
            switch (c) {
                case '"':
                    ss << "\\\"";
                    break;
                case '\\':
                    ss << "\\\\";
                    break;
                case '\n':
                    ss << "\\n";
                    break;
                case '\r':
                    ss << "\\r";
                    break;
                case '\t':
                    ss << "\\t";
                    break;
                default:
                    if (c < 32) {
                        ss << "\\u" << std::hex << (int)c;
                    } else {
                        ss << c;
                    }
                    break;
            }
        }
        return ss.str();
    }

    static void parse_value(const std::string& str, size_t& pos, json& result) {
        skip_whitespace(str, pos);
        char c = str[pos];

        if (c == 'n') {
            pos += 4;  // null
            result.type_ = value_t::null;
        } else if (c == 't') {
            pos += 4;  // true
            result.type_ = value_t::boolean;
            result.bool_value_ = true;
        } else if (c == 'f') {
            pos += 5;  // false
            result.type_ = value_t::boolean;
            result.bool_value_ = false;
        } else if (c == '"') {
            result.type_ = value_t::string;
            result.string_value_ = parse_string(str, pos);
        } else if (c == '[') {
            result.type_ = value_t::array;
            pos++;
            skip_whitespace(str, pos);
            if (str[pos] != ']') {
                while (true) {
                    json item;
                    parse_value(str, pos, item);
                    result.array_value_.push_back(item);
                    skip_whitespace(str, pos);
                    if (str[pos] == ',') {
                        pos++;
                        skip_whitespace(str, pos);
                    } else {
                        break;
                    }
                }
            }
            if (str[pos] == ']') pos++;
        } else if (c == '{') {
            result.type_ = value_t::object;
            pos++;
            skip_whitespace(str, pos);
            if (str[pos] != '}') {
                while (true) {
                    skip_whitespace(str, pos);
                    std::string key = parse_string(str, pos);
                    skip_whitespace(str, pos);
                    if (str[pos] == ':') {
                        pos++;
                        skip_whitespace(str, pos);
                        json value;
                        parse_value(str, pos, value);
                        result.object_value_[key] = value;
                    }
                    skip_whitespace(str, pos);
                    if (str[pos] == ',') {
                        pos++;
                        skip_whitespace(str, pos);
                    } else {
                        break;
                    }
                }
            }
            if (str[pos] == '}') pos++;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            parse_number(str, pos, result);
        } else {
            throw std::runtime_error("invalid JSON at position " + std::to_string(pos));
        }
    }

    static void skip_whitespace(const std::string& str, size_t& pos) {
        while (pos < str.size() &&
               (str[pos] == ' ' || str[pos] == '\n' || str[pos] == '\r' || str[pos] == '\t')) {
            pos++;
        }
    }

    static std::string parse_string(const std::string& str, size_t& pos) {
        if (str[pos] != '"') return "";
        pos++;
        std::ostringstream ss;
        while (pos < str.size()) {
            char c = str[pos++];
            if (c == '"') break;
            if (c == '\\') {
                if (pos >= str.size()) break;
                char esc = str[pos++];
                switch (esc) {
                    case '"':
                        ss << '"';
                        break;
                    case '\\':
                        ss << '\\';
                        break;
                    case 'n':
                        ss << '\n';
                        break;
                    case 'r':
                        ss << '\r';
                        break;
                    case 't':
                        ss << '\t';
                        break;
                    default:
                        ss << esc;
                        break;
                }
            } else {
                ss << c;
            }
        }
        return ss.str();
    }

    static void parse_number(const std::string& str, size_t& pos, json& result) {
        size_t start = pos;
        if (str[pos] == '-') pos++;
        while (pos < str.size() && str[pos] >= '0' && str[pos] <= '9') pos++;
        if (str[pos] == '.') {
            pos++;
            while (pos < str.size() && str[pos] >= '0' && str[pos] <= '9') pos++;
            if (str[pos] == 'e' || str[pos] == 'E') {
                pos++;
                if (str[pos] == '+' || str[pos] == '-') pos++;
                while (pos < str.size() && str[pos] >= '0' && str[pos] <= '9') pos++;
            }
            result.type_ = value_t::number_float;
            result.float_value_ = std::stod(str.substr(start, pos - start));
        } else {
            result.type_ = value_t::number_integer;
            result.int_value_ = std::stoi(str.substr(start, pos - start));
        }
    }
};

}  // namespace nlohmann