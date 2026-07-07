#include "context/ContextManager.h"

namespace devops::context
{
    void ContextManager::AddUserInput(const std::string & input)
    {
        messages_.push_back("User: " + input);
    }

    void ContextManager::AddAgentOutput(const std::string & output)
    {
        messages_.push_back("Agent: " + output);
    }

    std::vector<std::string> ContextManager::GetMessages()  const
    {
        return messages_;
    }

    void ContextManager::Clear()
    {
        messages_.clear();
    }

}   // namespace devops::context