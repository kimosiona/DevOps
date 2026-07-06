#pragma once

#include <string>

#include "Task.h"

namespace devops::agent {

class Agent {
public:
    Task CreateTask(const std::string& input);
    Task RunTask(Task task);

private:
    int next_task_id_ = 1;
};

}  // namespace devops::agent
