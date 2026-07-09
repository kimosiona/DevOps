#pragma once

#include <string>

#include "permission/PermissionManager.h"
#include "tools/ToolResult.h"

namespace devops::tools {
class ToolDispatcher {
   public:
    ToolResult Execute(const std::string& input, bool permission_approved = false) const;

   private:
    ToolResult ExecuteRead(const std::string& path, bool permission_approved = false) const;
    ToolResult ExecuteWrite(const std::string& path, const std::string& content,
                            bool permission_approved = false) const;
    ToolResult ExecuteEdit(const std::string& path, const std::string& old_text,
                           const std::string& new_text, bool permission_approved = false) const;
    ToolResult ExecuteShell(const std::string& command, bool permission_approved = false) const;

    ToolResult ExecuteHistory() const;
    ToolResult ExecuteReplay(const std::string& task_id) const;
    permission::PermissionManager permission_manager_;
};

}  // namespace devops::tools
