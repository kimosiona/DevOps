#pragma once

#include <string>
#include <vector>

namespace devops::context {
class ContextManager {
   public:
    ContextManager();
    explicit ContextManager(std::string context_path);

    void AddUserInput(const std::string& input);
    void AddAgentOutput(const std::string& output);
    std::vector<std::string> GetMessages() const;
    bool Clear();
    bool Load();
    bool Save() const;
    std::string FormatMessages() const;
    std::string GetLastError() const;
    std::string GetContextPath() const;

   private:
    void EnsureDataDirectory() const;
    void AddMessage(const std::string& role, const std::string& text);

    std::string context_path_;
    std::vector<std::string> messages_;
    std::string last_error_;
};

}  // namespace devops::context
