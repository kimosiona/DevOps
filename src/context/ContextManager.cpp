#include "context/ContextManager.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "runtime/RuntimePaths.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace devops::context {
namespace {

constexpr int kContextVersion = 1;

std::string CurrentTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);

    std::ostringstream output;
    output << std::put_time(std::localtime(&time), "%Y-%m-%dT%H:%M:%S");
    return output.str();
}

int ParseMessageNumber(const std::string& message_id) {
    const std::string prefix = "message-";
    if (message_id.rfind(prefix, 0) != 0) {
        return 0;
    }

    try {
        return std::stoi(message_id.substr(prefix.size()));
    } catch (...) {
        return 0;
    }
}

bool HasStringField(const nlohmann::json& object, const char* field) {
    return object.contains(field) && object[field].is_string();
}

std::string ContextTaskKey(const ContextMessage& message) {
    if (message.task_id.empty()) {
        return "message:" + message.id;
    }
    return "task:" + message.task_id;
}

bool ReplaceContextFile(const fs::path& temporary_path, const fs::path& context_path) {
#ifdef _WIN32
    return MoveFileExW(temporary_path.c_str(), context_path.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code error;
    fs::rename(temporary_path, context_path, error);
    return !error;
#endif
}

void RemoveTemporaryFile(const fs::path& temporary_path) {
    std::error_code error;
    fs::remove(temporary_path, error);
}

}  // namespace

ContextManager::ContextManager()
    : ContextManager(runtime::ResolveStateFile("context.json", "data/context.json").string(), {}) {}

ContextManager::ContextManager(std::string context_path, ContextLimits limits)
    : context_path_(std::move(context_path)), limits_(limits) {
    std::error_code error;
    workspace_path_ = fs::current_path(error).string();
    if (error) {
        workspace_path_ = ".";
    }
    Load();
}

bool ContextManager::AddUserInput(const std::string& input, const std::string& task_id) {
    return AddMessage("user", "text", input, task_id);
}

bool ContextManager::AddAgentOutput(const std::string& output, const std::string& task_id,
                                    const std::string& type) {
    return AddMessage("assistant", type, output, task_id);
}

const std::vector<ContextMessage>& ContextManager::GetMessages() const {
    return messages_;
}

bool ContextManager::Clear() {
    messages_.clear();
    last_error_.clear();
    next_message_id_ = 1;

    if (!Save()) {
        last_error_ = "Context clear failed: unable to save " + context_path_ + ".";
        return false;
    }
    return true;
}

bool ContextManager::Load() {
    messages_.clear();
    last_error_.clear();
    next_message_id_ = 1;

    std::ifstream file(context_path_);
    if (!file.is_open()) {
        return true;
    }

    try {
        nlohmann::json document;
        file >> document;
        file.close();

        if (!document.is_object()) {
            throw std::runtime_error("root value must be an object");
        }
        if (!document.contains("version") || !document["version"].is_number_integer() ||
            document["version"].get<int>() != kContextVersion) {
            throw std::runtime_error("unsupported or missing context version");
        }
        if (!HasStringField(document, "conversation_id")) {
            throw std::runtime_error("conversation_id must be a string");
        }
        if (!HasStringField(document, "workspace")) {
            throw std::runtime_error("workspace must be a string");
        }
        if (!document.contains("messages") || !document["messages"].is_array()) {
            throw std::runtime_error("messages must be an array");
        }

        std::vector<ContextMessage> loaded_messages;
        int max_message_id = 0;

        for (const auto& value : document["messages"]) {
            if (!value.is_object() || !HasStringField(value, "id") ||
                !HasStringField(value, "task_id") || !HasStringField(value, "role") ||
                !HasStringField(value, "type") || !HasStringField(value, "content") ||
                !HasStringField(value, "timestamp")) {
                throw std::runtime_error("each message must contain string metadata fields");
            }

            ContextMessage message;
            message.id = value["id"].get<std::string>();
            message.task_id = value["task_id"].get<std::string>();
            message.role = value["role"].get<std::string>();
            message.type = value["type"].get<std::string>();
            message.content = value["content"].get<std::string>();
            message.timestamp = value["timestamp"].get<std::string>();

            max_message_id = std::max(max_message_id, ParseMessageNumber(message.id));
            loaded_messages.push_back(std::move(message));
        }

        conversation_id_ = document["conversation_id"].get<std::string>();
        workspace_path_ = document["workspace"].get<std::string>();
        messages_ = std::move(loaded_messages);
        next_message_id_ = max_message_id + 1;

        const bool trimmed = TrimToLimits();
        if (trimmed && !Save()) {
            last_error_ =
                "Context load failed: unable to persist trimmed context to " + context_path_ + ".";
            return false;
        }
        return true;
    } catch (const std::exception& error) {
        messages_.clear();
        next_message_id_ = 1;
        last_error_ = "Context load failed: " + std::string(error.what()) + ".";
        return false;
    }
}

bool ContextManager::Save() const {
    fs::path temporary_path = context_path_;
    temporary_path += ".tmp";

    try {
        EnsureDataDirectory();

        nlohmann::json document;
        document["version"] = kContextVersion;
        document["conversation_id"] = conversation_id_;
        document["workspace"] = workspace_path_;
        document["messages"] = nlohmann::json::array();

        for (const auto& message : messages_) {
            document["messages"].push_back({
                {"id", message.id},
                {"task_id", message.task_id},
                {"role", message.role},
                {"type", message.type},
                {"content", message.content},
                {"timestamp", message.timestamp},
            });
        }

        RemoveTemporaryFile(temporary_path);
        std::ofstream file(temporary_path, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            RemoveTemporaryFile(temporary_path);
            return false;
        }

        file << document.dump(2) << '\n';
        file.flush();
        if (!file.good()) {
            file.close();
            RemoveTemporaryFile(temporary_path);
            return false;
        }

        file.close();
        if (!file.good()) {
            RemoveTemporaryFile(temporary_path);
            return false;
        }

        if (!ReplaceContextFile(temporary_path, fs::path(context_path_))) {
            RemoveTemporaryFile(temporary_path);
            return false;
        }

        return true;
    } catch (...) {
        RemoveTemporaryFile(temporary_path);
        return false;
    }
}

std::string ContextManager::FormatMessages() const {
    if (!last_error_.empty()) {
        return last_error_;
    }

    if (messages_.empty()) {
        return "No context found.";
    }

    std::ostringstream output;
    output << "=== Context (" << messages_.size() << " messages) ===\n";
    for (const auto& message : messages_) {
        output << "  " << (message.role == "user" ? "User" : "Agent") << ": " << message.content
               << '\n';
    }
    return output.str();
}

std::string ContextManager::GetLastError() const {
    return last_error_;
}

std::string ContextManager::GetContextPath() const {
    return context_path_;
}

void ContextManager::EnsureDataDirectory() const {
    const fs::path directory = fs::path(context_path_).parent_path();
    if (!directory.empty() && !fs::exists(directory)) {
        fs::create_directories(directory);
    }
}

bool ContextManager::AddMessage(const std::string& role, const std::string& type,
                                const std::string& text, const std::string& task_id) {
    last_error_.clear();

    ContextMessage message;
    message.id = "message-" + std::to_string(next_message_id_++);
    message.task_id = task_id;
    message.role = role;
    message.type = type;
    message.content = text;
    message.timestamp = CurrentTimestamp();
    messages_.push_back(std::move(message));
    TrimToLimits();

    if (!Save()) {
        last_error_ = "Context save failed: unable to write " + context_path_ + ".";
        return false;
    }
    return true;
}

bool ContextManager::TrimToLimits() {
    if (messages_.empty()) {
        return false;
    }

    std::vector<std::string> task_order;
    std::unordered_set<std::string> seen_tasks;
    std::unordered_map<std::string, std::size_t> task_bytes;
    std::size_t total_bytes = 0;

    for (const auto& message : messages_) {
        const std::string task_key = ContextTaskKey(message);
        if (seen_tasks.insert(task_key).second) {
            task_order.push_back(task_key);
        }
        task_bytes[task_key] += message.content.size();
        total_bytes += message.content.size();
    }

    const std::size_t max_tasks = std::max<std::size_t>(1, limits_.max_tasks);
    bool trimmed = false;

    while (task_order.size() > 1 &&
           (task_order.size() > max_tasks || total_bytes > limits_.max_content_bytes)) {
        const std::string oldest_task = task_order.front();
        total_bytes -= task_bytes[oldest_task];
        messages_.erase(std::remove_if(messages_.begin(), messages_.end(),
                                       [&oldest_task](const ContextMessage& message) {
                                           return ContextTaskKey(message) == oldest_task;
                                       }),
                        messages_.end());
        task_order.erase(task_order.begin());
        trimmed = true;
    }

    return trimmed;
}

}  // namespace devops::context
