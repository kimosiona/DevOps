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
#include <utility>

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

ContextManager::ContextManager() : ContextManager("data/context.json") {}

ContextManager::ContextManager(std::string context_path) : context_path_(std::move(context_path)) {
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
        output << "  " << (message.role == "user" ? "User" : "Agent") << ": "
               << message.content << '\n';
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

    if (!Save()) {
        last_error_ = "Context save failed: unable to write " + context_path_ + ".";
        return false;
    }
    return true;
}

}  // namespace devops::context
