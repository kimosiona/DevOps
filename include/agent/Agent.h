#pragma once

#include <string>

#include "agent/Task.h"
#include "context/ContextManager.h"
#include "logging/Logger.h"
#include "storage/HistoryStorage.h"
#include "tools/ToolDispatcher.h"

namespace devops::agent {

class Agent {
   public:
    Agent();
    Task CreateTask(const std::string& input);
    Task RunTask(Task task, bool permission_approved = false);
    Task DenyPermission(Task task);

   private:
    int next_task_id_ = 1;
    context::ContextManager context_;
    tools::ToolDispatcher tool_dispatcher_;
    logging::Logger logger_;
    storage::Storage storage_;
};

}  // namespace devops::agent
