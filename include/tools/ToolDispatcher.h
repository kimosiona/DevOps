#pragma once

#include <filesystem>
#include <map>
#include <string>

#include "mcp/McpClient.h"
#include "permission/PermissionManager.h"
#include "skills/SkillRegistry.h"
#include "tools/ToolResult.h"

namespace devops::tools {
class ToolDispatcher {
   public:
    ToolDispatcher();
    ToolResult Execute(const std::string& input, bool permission_approved = false);
    ToolResult ExecuteEdit(const std::string& path, const std::string& old_text,
                           const std::string& new_text,
                           bool permission_approved = false) const;

   private:
    ToolResult ExecuteRead(const std::string& path, bool permission_approved = false) const;
    ToolResult ExecuteWrite(const std::string& path, const std::string& content,
                            bool permission_approved = false) const;
    ToolResult ExecuteShell(const std::string& command, bool permission_approved = false);
    ToolResult ExecuteDiff(const std::string& path = "") const;

    ToolResult ExecuteHistory() const;
    ToolResult ExecuteHistoryDetail(const std::string& task_id) const;
    ToolResult ExecuteHistoryClear() const;

    ToolResult ExecuteContext() const;
    ToolResult ExecuteContextClear() const;
    ToolResult ExecuteReplay(const std::string& task_id) const;
    ToolResult ExecuteRerun(const std::string& task_id, bool permission_approved = false);
    ToolResult ExecuteCiDiagnosis(const std::string& path, bool permission_approved = false) const;
    ToolResult ExecuteGitLabCiDiagnosis(const std::string& job_id,
                                        bool permission_approved = false) const;
    ToolResult ExecuteWebSearch(const std::string& query) const;
    ToolResult ExecuteMcpServers() const;
    ToolResult ExecuteMcpTools() const;
    ToolResult ExecutePwd() const;
    ToolResult ExecuteList(const std::string& path) const;
    ToolResult ExecuteMcpCall(const std::string& tool_name, const std::string& arguments,
                              bool permission_approved = false) const;

    mutable std::map<std::string, std::string> diffs_;
    mutable std::string last_diff_file_;
    mcp::McpClient mcp_client_;
    skills::SkillRegistry skill_registry_;
    permission::PermissionManager permission_manager_;

    std::filesystem::path shell_working_directory_;
};

}  // namespace devops::tools
