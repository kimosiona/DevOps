#include "storage/HistoryStorage.h"

#include <fstream>
#include <filesystem>
#include <chrono>
#include <iomanip>
#include <sstream>

namespace devops::storage {
    
namespace fs = std::filesystem;


//辅助函数


//获取时间2026-07-08 14:30:25
std::string GetTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << std::put_time(std::localtime(&time_t), "%Y-%m-%d %H:%M:%S");
    return ss.str();
}

//字符串特殊字符转义
std::string EscapeJson(const std::string& s) {
    std::string result;
    for (char c : s) {
        switch (c) {
            case '"':  result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:   result += c; break;
        }
    }
    return result;
}


//JSON 转义反转义
//还原操作
std::string UnescapeJson(const std::string& s) {
    std::string result;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            switch (s[i + 1]) {
                case '"':  result += '"';  i++; break;
                case '\\': result += '\\'; i++; break;
                case 'n':  result += '\n'; i++; break;
                case 'r':  result += '\r'; i++; break;
                case 't':  result += '\t'; i++; break;
                default:   result += s[i]; break;
            }
        } else {
            result += s[i];
        }
    }
    return result;
}



//Task → JSON 字符串

std::string TaskToJsonString(const agent::Task& task) {
    std::ostringstream ss;
    ss << "{";
    ss << "\"id\":\"" << EscapeJson(task.id) << "\",";
    ss << "\"input\":\"" << EscapeJson(task.input) << "\",";
    ss << "\"status\":\"" << agent::ToString(task.status) << "\",";
    ss << "\"result\":\"" << EscapeJson(task.result) << "\",";
    ss << "\"error\":\"" << EscapeJson(task.error) << "\",";
    ss << "\"steps\":[";
    for (size_t i = 0; i < task.steps.size(); ++i) {
        ss << "\"" << EscapeJson(task.steps[i]) << "\"";
        if (i + 1 < task.steps.size()) ss << ",";
    }
    ss << "],";
    ss << "\"timestamp\":\"" << GetTimestamp() << "\"";
    ss << "}";
    return ss.str();
}

//解析 JSON 对象中的字符串值
std::string ExtractJsonString(const std::string& json, const std::string& key) {
    std::string pattern = "\"" + key + "\":\"";
    size_t start = json.find(pattern);
    if (start == std::string::npos) return "";
    start += pattern.size();
    size_t end = start;
    while (end < json.size()) {
        if (json[end] == '\\' && end + 1 < json.size() && json[end + 1] == '"') {
            end += 2;
            continue;
        }
        if (json[end] == '"') break;
        end++;
    }
    if (end == json.size()) return "";
    return UnescapeJson(json.substr(start, end - start));
}


//解析 JSON 数组
std::vector<std::string> ExtractJsonArray(const std::string& json, const std::string& key) {
    std::vector<std::string> result;
    std::string pattern = "\"" + key + "\":[";
    size_t start = json.find(pattern);
    if (start == std::string::npos) return result;
    start += pattern.size();
    size_t end = start;
    int bracket_count = 1;
    while (end < json.size() && bracket_count > 0) {
        if (json[end] == '[') bracket_count++;
        else if (json[end] == ']') bracket_count--;
        end++;
    }
    if (bracket_count != 0) return result;
    std::string array_str = json.substr(start, end - start - 1);
    
    // 解析数组中的每个字符串
    size_t pos = 0;
    while (pos < array_str.size()) {
        while (pos < array_str.size() && (array_str[pos] == ' ' || array_str[pos] == ',')) pos++;
        if (pos >= array_str.size()) break;
        if (array_str[pos] != '"') break;
        pos++;
        size_t str_start = pos;
        while (pos < array_str.size()) {
            if (array_str[pos] == '\\' && pos + 1 < array_str.size() && array_str[pos + 1] == '"') {
                pos += 2;
                continue;
            }
            if (array_str[pos] == '"') break;
            pos++;
        }
        if (pos >= array_str.size()) break;
        std::string item = UnescapeJson(array_str.substr(str_start, pos - str_start));
        result.push_back(item);
        pos++;
    }
    return result;
}


//解析任务状态
agent::TaskStatus ParseStatus(const std::string& status_str) {
    if (status_str == "waiting") return agent::TaskStatus::Waiting;
    if (status_str == "planning") return agent::TaskStatus::Planning;
    if (status_str == "running") return agent::TaskStatus::Running;
    if (status_str == "done") return agent::TaskStatus::Done;
    if (status_str == "failed") return agent::TaskStatus::Failed;
    if (status_str == "needPermission") return agent::TaskStatus::NeedPermission;
    return agent::TaskStatus::Waiting;
}



//JSON 字符串 → Task
agent::Task JsonStringToTask(const std::string& json_str) {
    agent::Task task;
    task.id = ExtractJsonString(json_str, "id");
    task.input = ExtractJsonString(json_str, "input");
    task.status = ParseStatus(ExtractJsonString(json_str, "status"));
    task.result = ExtractJsonString(json_str, "result");
    task.error = ExtractJsonString(json_str, "error");
    task.steps = ExtractJsonArray(json_str, "steps");
    return task;
}










//头文件具体功能实现
Storage::Storage()
    : history_path_("data/history.json") {
    EnsureDataDirectory();
}

void Storage::EnsureDataDirectory() {
    try {
        fs::path dir = fs::path(history_path_).parent_path();
        if (!dir.empty() && !fs::exists(dir)) {
            fs::create_directories(dir);
        }
    } catch (...) {
        // 忽略
    }
}

std::string Storage::GetHistoryPath() const {
    return history_path_;
}




// ============================================================
// 保存任务
// ============================================================
bool Storage::SaveTask(const agent::Task& task) {
    try {
        auto tasks = LoadHistory();
        
        bool found = false;
        for (auto& existing : tasks) {
            if (existing.id == task.id) {
                existing = task;
                found = true;
                break;
            }
        }
        if (!found) {
            tasks.push_back(task);
        }

        std::ofstream file(history_path_);
        if (!file.is_open()) return false;

        file << "[\n";
        for (size_t i = 0; i < tasks.size(); ++i) {
            file << "  " << TaskToJsonString(tasks[i]);
            if (i + 1 < tasks.size()) file << ",";
            file << "\n";
        }
        file << "]\n";
        file.close();
        return true;

    } catch (...) {
        return false;
    }
}

// ============================================================
// 加载所有历史任务
// ============================================================
std::vector<agent::Task> Storage::LoadHistory() {
    std::vector<agent::Task> tasks;

    try {
        std::ifstream file(history_path_);
        if (!file.is_open()) return tasks;

        std::string content;
        std::string line;
        while (std::getline(file, line)) {
            content += line;
        }
        file.close();

        size_t pos = content.find('[');
        if (pos == std::string::npos) return tasks;
        pos++;

        int bracket_count = 1;
        std::string current_obj;
        bool in_string = false;
        bool escape = false;

        while (pos < content.size() && bracket_count > 0) {
            char c = content[pos];
            
            if (escape) {
                escape = false;
                current_obj += c;
                pos++;
                continue;
            }
            
            if (c == '\\') {
                escape = true;
                current_obj += c;
                pos++;
                continue;
            }
            
            if (c == '"') {
                in_string = !in_string;
                current_obj += c;
                pos++;
                continue;
            }
            
            if (!in_string) {
                if (c == '{') {
                    bracket_count++;
                    current_obj += c;
                } else if (c == '}') {
                    bracket_count--;
                    current_obj += c;
                    if (bracket_count == 1) {
                        tasks.push_back(JsonStringToTask(current_obj));
                        current_obj.clear();
                    }
                } else if (c == ',' && bracket_count == 1) {
                    // 对象之间的逗号，跳过
                } else {
                    current_obj += c;
                }
            } else {
                current_obj += c;
            }
            pos++;
        }

    } catch (...) {
        // 解析失败返回空
    }

    return tasks;
}

// ============================================================
// 加载单个任务
// ============================================================
bool Storage::LoadTask(const std::string& task_id, agent::Task& task) {
    auto tasks = LoadHistory();
    for (const auto& t : tasks) {
        if (t.id == task_id) {
            task = t;
            return true;
        }
    }
    return false;
}


// ============================================================
// 清空历史
// ============================================================
bool Storage::ClearHistory() {
    try {
        std::ofstream file(history_path_);
        if (!file.is_open()) return false;
        file << "[]\n";
        file.close();
        return true;
    } catch (...) {
        return false;
    }
}


}