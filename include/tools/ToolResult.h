#pragma once

#include <string>

#include "permission/PermissionRequest.h"

namespace devops::tools {
struct ToolResult {
    bool success = false;
    bool need_permission = false;
    permission::PermissionRequest permission_request;
    std::string proposed_diff;
    std::string output;
    std::string error;
    bool has_tool_execution = false;
    std::string tool_name;
    std::string tool_params;
    long long duration_ms = 0;
};
}  // namespace devops::tools
