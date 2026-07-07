#pragma once

#include <string>

namespace devops::permission {

struct PermissionDecision {
    bool allowed;
    std::string message;
};

}  // namespace devops::permission
