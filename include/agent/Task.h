#pragma once

#include <string>

namespace devops::agent {

enum class TaskStatus {
    Waiting,
    Planning,
    Running,
    Done,
    Failed
};

std::string ToString(TaskStatus status);

//defination of a task, including id, input, status and result
struct Task {
    std::string id;
    std::string input;
    TaskStatus status = TaskStatus::Waiting;
    std::string result;
};

}  // namespace devops::agent
