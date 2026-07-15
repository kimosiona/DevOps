#pragma once

#include <string>
#include <vector>

#include "permission/PermissionRequest.h"
namespace devops::agent {

enum class TaskStatus {
    Waiting,
    Planning,
    Running,
    NeedPermission,  // waiting the user's perimission
    Done,
    Failed
};

std::string ToString(TaskStatus status);

// defination of a task, including id, input, status and result
struct Task {
    std::string id;
    std::string input;
    TaskStatus status = TaskStatus::Waiting;
    std::string result;
    std::string error;
    std::vector<std::string> steps;  // store the steps into logs
    bool need_permission = false;
    permission::PermissionRequest permission_request;
    std::string proposed_diff;
};

}  // namespace devops::agent
