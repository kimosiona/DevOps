#pragma once

#include <string>

namespace devops::tools {
struct ToolResult {
    bool success = false;
    std::string output;
    std::string error;
};
}  // namespace devops::tools
