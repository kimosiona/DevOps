#pragma once

#include <string>

#include "permission/PermissionRequest.h"

namespace devops::tools {
struct ToolResult {
    bool success = false;
    bool need_permission = false;
    permission::PermissionRequest permission_request;
    std::string output;
    std::string error;
};
}  // namespace devops::tools
