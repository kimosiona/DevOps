#include "storage/HistoryStorage.h"
#include "storage/json(useless).h"

#include <fstream>
#include <filesystem>
#include <chrono>
#include <iomanip>
#include <sstream>


using json = nlohmann::json;

namespace devops::storage {
    
namespace fs = std::filesystem;


//辅助函数


//获取时间2026-07-08 14:30:25
// ============================================================
// 辅助函数
// ============================================================

std::string GetTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << std::put_time(std::localtime(&time_t), "%Y-%m-%d %H:%M:%S");
    return ss.str();
}

agent::TaskStatus ParseStatus(const std::string& status_str) {
    if (status_str == "waiting") return agent::TaskStatus::Waiting;
    if (status_str == "planning") return agent::TaskStatus::Planning;
    if (status_str == "running") return agent::TaskStatus::Running;
    if (status_str == "done") return agent::TaskStatus::Done;
    if (status_str == "failed") return agent::TaskStatus::Failed;
    if (status_str == "needPermission") return agent::TaskStatus::NeedPermission;
    return agent::TaskStatus::Waiting;
}

// ============================================================
// Task ↔ JSON 转换（用 nlohmann/json）
// ============================================================

std::string TaskToJsonString(const agent::Task& task) {
    json j;
    j["id"] = task.id;
    j["input"] = task.input;
    j["status"] = agent::ToString(task.status);
    j["result"] = task.result;
    j["error"] = task.error;
    j["steps"] = task.steps;
    j["timestamp"] = GetTimestamp();
    return j.dump();  // 直接输出 JSON 字符串
}

agent::Task JsonStringToTask(const std::string& json_str) {
    try {
        json j = json::parse(json_str);
        agent::Task task;
        task.id = j.value("id", std::string(""));
        task.input = j.value("input", std::string(""));
        task.status = ParseStatus(j.value("status", std::string("waiting")));
        task.result = j.value("result", std::string(""));
        task.error = j.value("error", std::string(""));
        
        // 解析 steps 数组
        if (j.contains("steps") && j["steps"].is_array()) {
            for (size_t i = 0; i < j["steps"].size(); ++i) {
                task.steps.push_back(j["steps"][i].get_string());
            }
        }
        return task;
    } catch (const std::exception& e) {
        // 解析失败返回空任务
        return agent::Task{};
    }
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


