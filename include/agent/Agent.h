#pragma once

#include <string>
#include "agent/Task.h"
#include "context/ContextManager.h"

namespace devops::agent {

class Agent {
public:
    Task CreateTask(const std::string& input);
    Task RunTask(Task task);

private:
    int next_task_id_ = 1;
    context::ContextManager context_;

    bool IsReadCommnad(const std::string & input)   const;
    std::string ExtractReadPath(const std::string & input)  const;
};

}  // namespace devops::agent
