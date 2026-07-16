#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "agent/Task.h"
#include "context/ContextManager.h"
#include "llm/LlmClient.h"
#include "logging/Logger.h"
#include "storage/HistoryStorage.h"
#include "tools/ToolDispatcher.h"

namespace devops::agent {

class Agent {
   public:
    Agent();
    explicit Agent(std::shared_ptr<const llm::LlmClient> llm_client);
    Task CreateTask(const std::string& input);
    Task RunTask(Task task, bool permission_approved = false);
    Task DenyPermission(Task task);

   private:
    struct PendingLlmExecution {
        llm::LlmRequest request;
        std::vector<llm::LlmToolCall> tool_calls;
        std::map<std::string, std::string> mcp_tool_names;
        std::size_t next_tool_call_index = 0;
        std::size_t web_search_attempts = 0;
        std::size_t closed_web_search_calls = 0;
        bool web_search_closed = false;
        bool web_search_has_results = false;
        std::string latest_web_search_output;
    };

    tools::ToolResult ExecuteLlmTask(Task& task, bool permission_approved);

    int next_task_id_ = 1;
    std::shared_ptr<const llm::LlmClient> llm_client_;
    std::map<std::string, PendingLlmExecution> pending_llm_executions_;
    context::ContextManager context_;
    tools::ToolDispatcher tool_dispatcher_;
    logging::Logger logger_;
    storage::Storage storage_;
};

}  // namespace devops::agent
