#pragma once

#include <map>
#include <string>

#include "permission/PermissionManager.h"
#include "skills/SkillRegistry.h"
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
    ToolResult ExecuteDiff(const std::string& path = "") const;

    ToolResult ExecuteHistory() const;
    ToolResult ExecuteHistoryDetail(const std::string& task_id) const;
    ToolResult ExecuteHistoryClear() const;
    ToolResult ExecuteContext() const;
    ToolResult ExecuteContextClear() const;
    ToolResult ExecuteReplay(const std::string& task_id) const;
    ToolResult ExecuteRerun(const std::string& task_id, bool permission_approved = false) const;

    mutable std::map<std::string, std::string> diffs_;
    mutable std::string last_diff_file_;
    skills::SkillRegistry skill_registry_;
    permission::PermissionManager permission_manager_;
};

}  // namespace devops::tools
