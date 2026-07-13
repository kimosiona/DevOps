#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace devops::context {

struct ContextMessage {
    std::string id;
    std::string task_id;
    std::string role;
    std::string type;
    std::string content;
    std::string timestamp;
};

struct ContextLimits {
    std::size_t max_tasks = 10;
    std::size_t max_content_bytes = 50000;
};

class ContextManager {
   public:
    ContextManager();
    explicit ContextManager(std::string context_path, ContextLimits limits = {});

    bool AddUserInput(const std::string& input, const std::string& task_id = "");
    bool AddAgentOutput(const std::string& output, const std::string& task_id = "",
                        const std::string& type = "text");
    const std::vector<ContextMessage>& GetMessages() const;
    bool Clear();
    bool Load();
    bool Save() const;
    std::string FormatMessages() const;
    std::string GetLastError() const;
    std::string GetContextPath() const;

   private:
    void EnsureDataDirectory() const;
    bool AddMessage(const std::string& role, const std::string& type, const std::string& text,
                    const std::string& task_id);
    bool TrimToLimits();

    std::string context_path_;
    ContextLimits limits_;
    std::string conversation_id_ = "default";
    std::string workspace_path_;
    std::vector<ContextMessage> messages_;
    std::string last_error_;
    int next_message_id_ = 1;
};

}  // namespace devops::context
