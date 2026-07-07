#pragma once

#include <string>

namespace devops::permission {

struct PermissionDecision {
    bool allowed;           // 是否允许执行
    std::string message;    // 决策说明
};

}  // namespace devops::permission
