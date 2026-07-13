#pragma once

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

class ContextManager {
   public:
    ContextManager();
    explicit ContextManager(std::string context_path);

    void AddUserInput(const std::string& input, const std::string& task_id = "");
    void AddAgentOutput(const std::string& output, const std::string& task_id = "",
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
    void AddMessage(const std::string& role, const std::string& type, const std::string& text,
                    const std::string& task_id);

    std::string context_path_;
    std::string conversation_id_ = "default";
    std::string workspace_path_;
    std::vector<ContextMessage> messages_;
    std::string last_error_;
    int next_message_id_ = 1;
};

}  // namespace devops::context
