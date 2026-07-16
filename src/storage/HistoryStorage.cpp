#include "storage/HistoryStorage.h"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <vector>

#include "runtime/RuntimePaths.h"

using json = nlohmann::json;

namespace devops::storage {
namespace {

namespace fs = std::filesystem;

std::string GetTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);

    std::stringstream output;
    output << std::put_time(std::localtime(&time), "%Y-%m-%d %H:%M:%S");
    return output.str();
}

agent::TaskStatus ParseStatus(const std::string& status) {
    if (status == "waiting") return agent::TaskStatus::Waiting;
    if (status == "planning") return agent::TaskStatus::Planning;
    if (status == "running") return agent::TaskStatus::Running;
    if (status == "done") return agent::TaskStatus::Done;
    if (status == "failed") return agent::TaskStatus::Failed;
    if (status == "needPermission") return agent::TaskStatus::NeedPermission;
    return agent::TaskStatus::Waiting;
}

json TaskToJson(const agent::Task& task) {
    json value;
    value["id"] = task.id;
    value["input"] = task.input;
    value["status"] = agent::ToString(task.status);
    value["result"] = task.result;
    value["error"] = task.error;
    value["steps"] = task.steps;
    value["timestamp"] = GetTimestamp();
    return value;
}

agent::Task JsonToTask(const json& value) {
    agent::Task task;
    if (!value.is_object()) {
        return task;
    }

    task.id = value.value("id", std::string());
    task.input = value.value("input", std::string());
    task.status = ParseStatus(value.value("status", std::string("waiting")));
    task.result = value.value("result", std::string());
    task.error = value.value("error", std::string());

    if (value.contains("steps") && value["steps"].is_array()) {
        for (const auto& step : value["steps"]) {
            if (step.is_string()) {
                task.steps.push_back(step.get<std::string>());
            }
        }
    }

    return task;
}

}  // namespace

Storage::Storage()
    : history_path_(runtime::ResolveStateFile("history.json", "data/history.json").string()) {
    EnsureDataDirectory();
}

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

        json document = json::array();
        for (const auto& stored_task : tasks) {
            document.push_back(TaskToJson(stored_task));
        }

        std::ofstream file(history_path_, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            return false;
        }

        file << document.dump(2) << '\n';
        file.flush();
        return file.good();
    } catch (...) {
        return false;
    }
}

std::vector<agent::Task> Storage::LoadHistory() {
    std::vector<agent::Task> tasks;

    try {
        std::ifstream file(history_path_, std::ios::binary);
        if (!file.is_open()) {
            return tasks;
        }

        json document;
        file >> document;

        if (!document.is_array()) {
            return tasks;
        }

        for (const auto& value : document) {
            tasks.push_back(JsonToTask(value));
        }
    } catch (...) {
        return {};
    }

    return tasks;
}

bool Storage::LoadTask(const std::string& task_id, agent::Task& task) {
    const auto tasks = LoadHistory();
    for (const auto& stored_task : tasks) {
        if (stored_task.id == task_id) {
            task = stored_task;
            return true;
        }
    }
    return false;
}

bool Storage::ClearHistory() {
    try {
        std::ofstream file(history_path_, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            return false;
        }
        file << "[]\n";
        file.flush();
        return file.good();
    } catch (...) {
        return false;
    }
}

std::string Storage::GetHistoryPath() const {
    return history_path_;
}

void Storage::EnsureDataDirectory() {
    try {
        const fs::path directory = fs::path(history_path_).parent_path();
        if (!directory.empty() && !fs::exists(directory)) {
            fs::create_directories(directory);
        }
    } catch (...) {
    }
}

}  // namespace devops::storage
