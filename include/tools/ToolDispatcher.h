#pragma once

#include <string>

#include "permission/PermissionManager.h"
#include "tools/ToolResult.h"

namespace devops::tools {
class ToolDispatcher {
   public:
    ToolResult Execute(const std::string& input) const;

   private:
    ToolResult ExecuteRead(const std::string& path) const;
    ToolResult ExecuteWrite(const std::string& path, const std::string& content) const;
    ToolResult ExecuteShell(const std::string& command) const;

    permission::PermissionManager permission_manager_;
};

}  // namespace devops::tools
