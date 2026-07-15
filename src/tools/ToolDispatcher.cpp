#include "tools/ToolDispatcher.h"

#include <cctype>
#include <chrono>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <unordered_set>

#include "context/ContextManager.h"
#include "diagnostics/GitLabCiEvidenceCollector.h"
#include "diagnostics/RuleBasedCiDiagnosisEngine.h"
#include "storage/HistoryStorage.h"
#include "storage/ReplayService.h"
#include "tools/FileEditTool.h"
#include "tools/FileReadTool.h"
#include "tools/FileWriteTool.h"
#include "tools/HttpClient.h"
#include "tools/ShellTool.h"
#include "tools/ToolResult.h"
#include "tools/WebSearchTool.h"
#include "tui/DiffRenderer.h"
namespace {

constexpr std::size_t kMaxCiEvidenceChars = 1024 * 1024;

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

bool TryParseReadCommand(const std::string& input, std::string& path) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "read ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    path = Trim(trimmed.substr(prefix.size()));
    return !path.empty();
}

bool TryParseWriteCommand(const std::string& input, std::string& path, std::string& content) {
    const std::string prefix = "write ";
    const std::size_t command_start = input.find_first_not_of(" \t\n\r");

    if (command_start == std::string::npos ||
        input.compare(command_start, prefix.size(), prefix) != 0) {
        return false;
    }

    const std::size_t path_start = command_start + prefix.size();
    const std::size_t path_end = input.find_first_of(" \t\n\r", path_start);
    if (path_end == std::string::npos || path_end == path_start) {
        return false;
    }

    path = input.substr(path_start, path_end - path_start);
    content = input.substr(path_end + 1);
    return !content.empty();
}

bool TryParseEditCommand(const std::string& input, std::string& path, std::string& old_text,
                         std::string& new_text) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "edit ";
    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    std::istringstream stream(trimmed.substr(prefix.size()));
    stream >> path;
    if (path.empty()) {
        return false;
    }

    std::string replacement;
    std::getline(stream, replacement);
    replacement = Trim(replacement);

    const std::string delimiter = " => ";
    const std::size_t delimiter_position = replacement.find(delimiter);
    if (delimiter_position == std::string::npos) {
        return false;
    }

    old_text = Trim(replacement.substr(0, delimiter_position));
    new_text = Trim(replacement.substr(delimiter_position + delimiter.size()));
    return !old_text.empty();
}

bool TryParseShellCommand(const std::string& input, std::string& command) {
    const std::string trimmed = Trim(input);
    const std::string shell_prefix = "shell ";
    const std::string run_prefix = "run ";

    if (trimmed.rfind(shell_prefix, 0) == 0) {
        command = Trim(trimmed.substr(shell_prefix.size()));
        return !command.empty();
    }

    if (trimmed.rfind(run_prefix, 0) == 0) {
        command = Trim(trimmed.substr(run_prefix.size()));
        return !command.empty();
    }

    return false;
}

bool TryParseDiffCommand(const std::string& input, std::string& path) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "diff ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    path = Trim(trimmed.substr(prefix.size()));
    return !path.empty();
}

bool TryParseChangeDirectoryCommand(const std::string& command, std::string& directory) {
    const std::string trimmed = Trim(command);

    if (trimmed == "cd") {
        directory.clear();
        return true;
    }

    const std::string prefix = "cd ";
    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    directory = Trim(trimmed.substr(prefix.size()));

    // "shell cd src && ls"仍按一次普通 shell 命令执行
    // 单独的cd改变会话目录
    return directory.find_first_of("&|;\n\r") == std::string::npos;
}
bool TryParseReplayCommand(const std::string& input, std::string& task_id) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "replay ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    task_id = Trim(trimmed.substr(prefix.size()));
    return !task_id.empty();
}

bool TryParseRerunCommand(const std::string& input, std::string& task_id) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "rerun ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    task_id = Trim(trimmed.substr(prefix.size()));
    return !task_id.empty();
}

bool TryParseHistoryDetailCommand(const std::string& input, std::string& task_id) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "history ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    task_id = Trim(trimmed.substr(prefix.size()));
    return !task_id.empty() && task_id != "clear";
}

bool TryParseSkillCommand(const std::string& input, std::string& name, std::string& arguments) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "skill ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    std::istringstream stream(trimmed.substr(prefix.size()));
    stream >> name;

    std::getline(stream, arguments);
    arguments = Trim(arguments);

    return !name.empty();
}

bool TryParseMcpCallCommand(const std::string& input, std::string& tool_name,
                            std::string& arguments) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "mcp call ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    std::istringstream stream(trimmed.substr(prefix.size()));
    stream >> tool_name;

    std::getline(stream, arguments);
    arguments = Trim(arguments);

    return !tool_name.empty();
}

bool TryParseWebSearchCommand(const std::string& input, std::string& query) {
    const std::string trimmed = Trim(input);
    const std::string prefix = devops::tools::kWebSearchCommandPrefix;

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    query = Trim(trimmed.substr(prefix.size()));
    return !query.empty();
}

bool TryParseCiDiagnosisCommand(const std::string& input, std::string& path) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "ci diagnose ";
    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    path = Trim(trimmed.substr(prefix.size()));
    return !path.empty();
}

bool TryParseGitLabCiDiagnosisCommand(const std::string& input, std::string& job_id) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "ci diagnose gitlab ";
    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    job_id = Trim(trimmed.substr(prefix.size()));
    return !job_id.empty() && job_id.find_first_of(" \t\n\r") == std::string::npos;
}

std::string McpBaseToolName(const std::string& tool_name) {
    const auto separator = tool_name.rfind('.');
    std::string base_name =
        separator == std::string::npos ? tool_name : tool_name.substr(separator + 1);
    for (char& character : base_name) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return base_name;
}

bool IsReadOnlyMcpTool(const std::string& tool_name) {
    if (tool_name.rfind("filesystem.", 0) != 0) {
        return false;
    }
    static const std::unordered_set<std::string> read_only_tools = {
        "read_file",       "read_text_file",
        "read_media_file", "read_multiple_files",
        "list_directory",  "list_directory_with_sizes",
        "directory_tree",  "search_files",
        "get_file_info",   "list_allowed_directories"};
    return read_only_tools.find(McpBaseToolName(tool_name)) != read_only_tools.end();
}

bool IsDemoMcpTool(const std::string& tool_name) {
    return tool_name == "demo.echo" || tool_name == "demo.project_info";
}

std::string QualifiedMcpToolName(const devops::mcp::McpTool& tool) {
    if (tool.name.find('.') != std::string::npos || tool.server_name.empty()) {
        return tool.name;
    }
    return tool.server_name + "." + tool.name;
}

std::string QualifiedMcpUsage(const devops::mcp::McpTool& tool) {
    const std::string qualified_name = QualifiedMcpToolName(tool);
    const std::string prefix = "mcp call " + tool.name;
    if (tool.usage.rfind(prefix, 0) == 0) {
        return "mcp call " + qualified_name + tool.usage.substr(prefix.size());
    }
    return tool.usage;
}

devops::permission::PermissionRequest EvaluateMcpRisk(
    const devops::permission::PermissionManager& permission_manager, const std::string& tool_name,
    const std::string& arguments) {
    if (IsReadOnlyMcpTool(tool_name)) {
        return permission_manager.EvaluateRisk("file_read", arguments);
    }

    auto request = permission_manager.EvaluateRisk(
        "mcp_call", "tool=" + tool_name + (arguments.empty() ? "" : ", arguments=" + arguments));
    request.action = "mcp_call";
    request.reason =
        "MCP tools can perform external or mutating operations; explicit approval is required.";
    return request;
}

devops::tools::ToolResult NeedPermissionResult(
    const devops::permission::PermissionRequest& request) {
    devops::tools::ToolResult result;
    result.need_permission = true;
    result.permission_request = request;
    result.error = "Permission required: " + request.reason;
    return result;
}

void MarkExecution(devops::tools::ToolResult& result, const std::string& tool_name,
                   const std::string& params,
                   const std::chrono::steady_clock::time_point& started_at) {
    const auto elapsed = std::chrono::steady_clock::now() - started_at;
    result.has_tool_execution = true;
    result.tool_name = tool_name;
    result.tool_params = params;
    result.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
}

std::string FirstLine(const std::string& text) {
    const auto newline = text.find_first_of("\r\n");
    return newline == std::string::npos ? text : text.substr(0, newline);
}

std::string BuildTaskDetail(const devops::agent::Task& task, const std::string& title) {
    std::ostringstream output;
    output << "=== " << title << ": " << task.id << " ===\n";
    output << "Input: " << task.input << "\n";
    output << "Status: " << devops::agent::ToString(task.status) << "\n";

    if (!task.result.empty()) {
        output << "Result:\n" << task.result << "\n";
    }

    if (!task.error.empty()) {
        output << "Error:\n" << task.error << "\n";
    }

    if (!task.steps.empty()) {
        output << "Steps:\n";
        for (const auto& step : task.steps) {
            output << "  - " << step << "\n";
        }
    }

    return output.str();
}

}  // namespace

namespace devops::tools {

ToolDispatcher::ToolDispatcher() {
    std::error_code error;
    shell_working_directory_ = std::filesystem::current_path(error);

    if (error) {
        shell_working_directory_ = ".";
    }
}

ToolResult ToolDispatcher::Execute(const std::string& input, bool permission_approved) {
    std::string path;

    if (input == "history") {
        return ExecuteHistory();
    }

    if (input == "diff") {
        return ExecuteDiff();
    }

    if (input == "pwd") {
        return ExecutePwd();
    }

    if (input == "list" || input == "ls") {
    return ExecuteList(".");
    }

    if (input.rfind("list ", 0) == 0) {
    std::string path = Trim(input.substr(5));
    return ExecuteList(path);
    }

    if (input.rfind("ls ", 0) == 0) {
    std::string path = Trim(input.substr(3));
    return ExecuteList(path);
    }

    std::string task_id;
    if (input == "history clear") {
        return ExecuteHistoryClear();
    }

    if (input == "context") {
        return ExecuteContext();
    }

    if (input == "context clear") {
        return ExecuteContextClear();
    }

    if (input == "skills") {
        ToolResult result;
        std::ostringstream output;

        for (const auto& skill : skill_registry_.List()) {
            if (skill.enabled) {
                output << skill.name << " - " << skill.description << "\n";

                if (!skill.usage.empty()) {
                    output << "  Usage: " << skill.usage << "\n";
                }
            }
        }

        result.success = true;
        result.output = output.str();
        return result;
    }

    if (Trim(input) == "ci diagnose") {
        ToolResult result;
        result.error = "Usage: ci diagnose <job-log-file> | ci diagnose gitlab <job-id>";
        return result;
    }

    if (Trim(input) == "ci diagnose gitlab") {
        ToolResult result;
        result.error = "Usage: ci diagnose gitlab <job-id>";
        return result;
    }

    std::string gitlab_job_id;
    if (TryParseGitLabCiDiagnosisCommand(input, gitlab_job_id)) {
        return ExecuteGitLabCiDiagnosis(gitlab_job_id, permission_approved);
    }

    std::string ci_log_path;
    if (TryParseCiDiagnosisCommand(input, ci_log_path)) {
        return ExecuteCiDiagnosis(ci_log_path, permission_approved);
    }

    std::string web_query;

    if (Trim(input) == kWebSearchCommand) {
        ToolResult result;
        result.error = kWebSearchUsage;
        return result;
    }

    if (TryParseWebSearchCommand(input, web_query)) {
        return ExecuteWebSearch(web_query);
    }

    if (input == "mcp tools" || input == "mcp_tools") {
        return ExecuteMcpTools();
    }

    if (input == "mcp servers" || input == "mcp_servers") {
        return ExecuteMcpServers();
    }

    std::string mcp_tool_name;
    std::string mcp_arguments;
    if (TryParseMcpCallCommand(input, mcp_tool_name, mcp_arguments)) {
        return ExecuteMcpCall(mcp_tool_name, mcp_arguments, permission_approved);
    }

    std::string skill_name;
    std::string skill_arguments;

    if (TryParseSkillCommand(input, skill_name, skill_arguments)) {
        const auto invocation = skill_registry_.Invoke(skill_name, skill_arguments);

        if (!invocation.success) {
            ToolResult result;
            result.error = invocation.error;
            return result;
        }

        ToolResult result = Execute(invocation.command, permission_approved);

        if (!result.need_permission) {
            result.has_tool_execution = true;
            result.tool_name = "Skill:" + skill_name;
            result.tool_params = skill_arguments;
        }

        return result;
    }

    if (TryParseHistoryDetailCommand(input, task_id)) {
        return ExecuteHistoryDetail(task_id);
    }

    std::string diff_path;
    if (TryParseDiffCommand(input, diff_path)) {
        return ExecuteDiff(diff_path);
    }

    if (TryParseReplayCommand(input, task_id)) {
        return ExecuteReplay(task_id);
    }

    if (TryParseRerunCommand(input, task_id)) {
        return ExecuteRerun(task_id, permission_approved);
    }

    if (TryParseReadCommand(input, path)) {
        return ExecuteRead(path, permission_approved);
    }

    std::string content;
    if (TryParseWriteCommand(input, path, content)) {
        return ExecuteWrite(path, content, permission_approved);
    }

    std::string old_text;
    std::string new_text;
    if (TryParseEditCommand(input, path, old_text, new_text)) {
        return ExecuteEdit(path, old_text, new_text, permission_approved);
    }

    std::string command;
    if (TryParseShellCommand(input, command)) {
        return ExecuteShell(command, permission_approved);
    }

    ToolResult result;
    result.error = "Unknown command: " + input;
    return result;
}

ToolResult ToolDispatcher::ExecuteRead(const std::string& path, bool permission_approved) const {
    const auto request = permission_manager_.EvaluateRisk("file_read", path);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    const auto started_at = std::chrono::steady_clock::now();
    FileReadTool file_read_tool;
    const auto read_result = file_read_tool.Read(path);

    ToolResult result;
    result.success = read_result.success;
    if (read_result.success) {
        result.output = "FileReadTool read: " + path + "\n\n" + read_result.content;
    } else {
        result.error = "FileReadTool failed: " + read_result.error;
    }
    MarkExecution(result, "FileReadTool", "path=" + path, started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteWrite(const std::string& path, const std::string& content,
                                        bool permission_approved) const {
    const auto request = permission_manager_.EvaluateRisk("file_write", path);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    const auto started_at = std::chrono::steady_clock::now();
    FileWriteTool file_write_tool;
    const auto write_result = file_write_tool.Write(path, content);

    ToolResult result;
    result.success = write_result.success;
    if (write_result.success) {
        result.output = "FileWriteTool wrote: " + path;
        if (!write_result.diff.empty()) {
            diffs_[path] = write_result.diff;
            last_diff_file_ = path;
        }
    } else {
        result.error = "FileWriteTool failed: " + write_result.error;
    }
    MarkExecution(result, "FileWriteTool",
                  "path=" + path + ", bytes=" + std::to_string(content.size()), started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteEdit(const std::string& path, const std::string& old_text,
                                       const std::string& new_text,
                                       bool permission_approved) const {
    const auto request = permission_manager_.EvaluateRisk("file_edit", path);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    const auto started_at = std::chrono::steady_clock::now();
    FileEditTool file_edit_tool;
    const auto edit_result = file_edit_tool.Replace(path, old_text, new_text);

    ToolResult result;
    result.success = edit_result.success;
    if (edit_result.success) {
        result.output = "FileEditTool updated: " + path;
        if (!edit_result.diff.empty()) {
            diffs_[path] = edit_result.diff;
            last_diff_file_ = path;
        }
    } else {
        result.error = "FileEditTool failed: " + edit_result.error;
    }
    MarkExecution(result, "FileEditTool",
                  "path=" + path + ", old=" + old_text + ", new=" + new_text, started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteShell(const std::string& command, bool permission_approved) {
    const auto request = permission_manager_.EvaluateRisk("shell_exec", command);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    const auto started_at = std::chrono::steady_clock::now();

    std::string directory;
    if (TryParseChangeDirectoryCommand(command, directory)) {
        ToolResult result;

        if (directory.empty()) {
            result.error = "Usage: shell cd <directory>";
            return result;
        }

        namespace fs = std::filesystem;
        const fs::path input_path(directory);
        fs::path target =
            input_path.is_absolute() ? input_path : shell_working_directory_ / input_path;

        std::error_code error;
        target = fs::weakly_canonical(target, error);
        if (error || !fs::is_directory(target, error) || error) {
            result.error = "Cannot change directory: " + target.string();
            return result;
        }

        shell_working_directory_ = target;
        result.success = true;
        result.output = "Shell working directory: " + shell_working_directory_.string();
        MarkExecution(result, "ShellSession",
                      "cd " + directory + " ->" + shell_working_directory_.string(), started_at);
        return result;
    }
    ShellOptions options;
    options.workingDirectory = shell_working_directory_.string();

    ShellTool shell_tool;
    const auto shell_result = shell_tool.Execute(command, options);

    ToolResult result;
    result.success = shell_result.success;
    if (shell_result.success) {
        result.output = shell_result.output;
        if (result.output.empty()) {
            result.output = "Shell command finished with no output.";
        }
    } else {
        result.error = shell_result.error.empty() ? "Shell command failed with exit code " +
                                                        std::to_string(shell_result.exitCode)
                                                  : shell_result.error;
        if (!shell_result.errorOutput.empty()) {
            result.error += "\n" + shell_result.errorOutput;
        }
    }

    MarkExecution(result, "ShellTool",
                  "cwd=" + shell_working_directory_.string() + ", command = " + command,
                  started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteHistory() const {
    storage::Storage storage;
    auto tasks = storage.LoadHistory();

    ToolResult result;
    if (tasks.empty()) {
        result.success = true;
        result.output = "No history found.";
        return result;
    }

    std::ostringstream output;
    output << "=== History (" << tasks.size() << " tasks) ===\n";
    for (const auto& task : tasks) {
        output << "  [" << task.id << "] status=" << agent::ToString(task.status)
               << " input=" << task.input;
        if (!task.result.empty()) {
            output << " result=" << FirstLine(task.result);
        }
        if (!task.error.empty()) {
            output << " error=" << FirstLine(task.error);
        }
        output << " steps=" << task.steps.size() << "\n";
    }
    result.output = output.str();
    result.success = true;
    return result;
}

ToolResult ToolDispatcher::ExecuteHistoryDetail(const std::string& task_id) const {
    storage::Storage storage;
    agent::Task task;

    ToolResult result;
    if (!storage.LoadTask(task_id, task)) {
        result.error = "History detail failed: task not found: " + task_id;
        return result;
    }

    result.success = true;
    result.output = BuildTaskDetail(task, "Task");
    return result;
}

ToolResult ToolDispatcher::ExecuteHistoryClear() const {
    storage::Storage storage;

    ToolResult result;
    result.success = storage.ClearHistory();
    if (result.success) {
        result.output = "History cleared.";
    } else {
        result.error = "History clear failed.";
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteContext() const {
    context::ContextManager context_manager;

    ToolResult result;
    result.success = context_manager.GetLastError().empty();
    result.output = context_manager.FormatMessages();
    if (!result.success) {
        result.error = result.output;
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteContextClear() const {
    context::ContextManager context_manager;

    ToolResult result;
    result.success = context_manager.Clear();
    if (result.success) {
        result.output = "Context cleared.";
    } else {
        result.error = "Context clear failed.";
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteReplay(const std::string& task_id) const {
    storage::ReplayService replay_service;
    const auto replay_result = replay_service.ReplayTask(task_id);

    ToolResult result;
    result.success = replay_result.success;
    result.output = replay_result.output;
    result.error = replay_result.error;
    return result;
}

ToolResult ToolDispatcher::ExecuteRerun(const std::string& task_id, bool permission_approved) {
    storage::Storage storage;
    agent::Task task;

    ToolResult result;
    if (!storage.LoadTask(task_id, task)) {
        result.error = "Re-run failed: task not found: " + task_id;
        return result;
    }

    const auto rerun_result = Execute(task.input, permission_approved);
    if (rerun_result.need_permission) {
        return rerun_result;
    }

    result = rerun_result;
    if (rerun_result.success) {
        result.output = "=== Re-run " + task.id + " ===\nOriginal input: " + task.input + "\n\n" +
                        rerun_result.output;
    } else {
        result.error =
            "Re-run " + task.id + " failed for input: " + task.input + "\n" + rerun_result.error;
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteDiff(const std::string& path) const {
    ToolResult result;

    const std::string& target = path.empty() ? last_diff_file_ : path;
    if (target.empty()) {
        result.error = "No diff available. Edit or write a file first.";
        return result;
    }

    const auto it = diffs_.find(target);
    if (it == diffs_.end()) {
        result.error = "No diff available for: " + target;
        return result;
    }

    devops::tui::DiffRenderer diff_renderer;
    result.success = true;
    result.output = diff_renderer.Render(it->second, 80);
    return result;
}

ToolResult ToolDispatcher::ExecuteCiDiagnosis(const std::string& path,
                                              bool permission_approved) const {
    const auto permission_request = permission_manager_.EvaluateRisk("file_read", path);
    if (!permission_manager_.IsAutoApproved(permission_request) && !permission_approved) {
        return NeedPermissionResult(permission_request);
    }

    const auto started_at = std::chrono::steady_clock::now();
    FileReadTool file_read_tool;
    const auto read_result = file_read_tool.Read(path);

    ToolResult result;
    if (!read_result.success) {
        result.error = "CI diagnosis failed: " + read_result.error;
        MarkExecution(result, "CiDiagnosisEngine", "path=" + path, started_at);
        return result;
    }

    diagnostics::CiDiagnosisRequest diagnosis_request;
    diagnosis_request.target.provider = diagnostics::CiProvider::GitLab;
    const bool truncated = read_result.content.size() > kMaxCiEvidenceChars;
    const std::string evidence_content =
        truncated ? read_result.content.substr(read_result.content.size() - kMaxCiEvidenceChars)
                  : read_result.content;
    diagnosis_request.evidence.push_back(
        {"job_log", evidence_content, "read " + path, -1, truncated});

    diagnostics::RuleBasedCiDiagnosisEngine engine;
    const auto report = engine.Diagnose(diagnosis_request);
    result.success = true;
    result.output = diagnostics::FormatCiDiagnosisReport(report, diagnosis_request);
    MarkExecution(result, "CiDiagnosisEngine", "path=" + path, started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteGitLabCiDiagnosis(const std::string& job_id,
                                                    bool permission_approved) const {
    const diagnostics::GitLabCiConfig config = diagnostics::ReadGitLabCiConfigFromEnvironment();
    diagnostics::GitLabCiEvidenceCollector collector(
        config, std::make_shared<CurlHttpClient>(config.timeout_seconds));

    ToolResult result;
    const std::string configuration_error = collector.ValidateConfiguration();
    if (!configuration_error.empty()) {
        result.error = "GitLab CI diagnosis configuration error: " + configuration_error;
        return result;
    }

    auto permission_request = permission_manager_.EvaluateRisk(
        "gitlab_ci_read", "project=" + config.project_id + ", job=" + job_id);
    permission_request.action = "gitlab_ci_read";
    permission_request.reason =
        "Read GitLab job metadata, pipeline metadata, and job trace through the configured API.";
    if (!permission_manager_.IsAutoApproved(permission_request) && !permission_approved) {
        return NeedPermissionResult(permission_request);
    }

    const auto started_at = std::chrono::steady_clock::now();
    const auto collection = collector.Collect({job_id, kMaxCiEvidenceChars});
    if (!collection.success) {
        result.error = "GitLab CI evidence collection failed: " + collection.error;
        MarkExecution(result, "GitLabCiEvidenceCollector", "job_id=" + job_id, started_at);
        return result;
    }

    diagnostics::RuleBasedCiDiagnosisEngine engine;
    const auto report = engine.Diagnose(collection.diagnosis_request);
    std::ostringstream output;
    output << diagnostics::FormatCiDiagnosisReport(report, collection.diagnosis_request);
    if (!collection.warnings.empty()) {
        output << "Evidence collection warnings:\n";
        for (const auto& warning : collection.warnings) {
            output << "  - " << warning << "\n";
        }
    }

    result.success = true;
    result.output = output.str();
    MarkExecution(result, "GitLabCiEvidenceCollector", "job_id=" + job_id, started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteWebSearch(const std::string& query) const {
    const auto started_at = std::chrono::steady_clock::now();

    WebSearchTool web_search_tool;
    const auto search_response = web_search_tool.Search(query, 5);

    ToolResult result;
    result.success = search_response.success;

    if (!search_response.success) {
        result.error = "WebSearchTool failed: " + search_response.error;

        MarkExecution(result, "WebSearchTool", "query=" + query, started_at);

        return result;
    }

    std::ostringstream output;
    output << "=== Web Search ===\n";
    output << "Provider: " << search_response.provider << "\n";
    output << "Query: " << query << "\n";
    output << "Results: " << search_response.results.size() << "\n";

    if (search_response.results.empty()) {
        output << "No matching results.\n";
    }

    for (std::size_t index = 0; index < search_response.results.size(); index++) {
        const auto& item = search_response.results[index];

        output << "\n" << index + 1 << ". " << item.title << "\n";
        output << "   URL: " << item.url << "\n";
        output << "   " << item.snippet << "\n";
    }

    result.output = output.str();

    MarkExecution(result, "WebSearchTool",
                  "provider=" + search_response.provider + ", query=" + query, started_at);

    return result;
}

ToolResult ToolDispatcher::ExecuteMcpTools() const {
    const auto started_at = std::chrono::steady_clock::now();
    const auto tools = mcp_client_.ListTools();
    const auto runtime_error = mcp_client_.LastError();

    ToolResult result;
    std::ostringstream output;
    output << "=== MCP Tools (" << tools.size() << ") ===\n";
    if (tools.empty()) {
        output << "No discoverable MCP tools.\n";
        output << "Try 'mcp servers' to inspect configured servers.\n";
    }
    for (const auto& tool : tools) {
        output << QualifiedMcpToolName(tool) << " - " << tool.description << "\n";
        if (!tool.usage.empty()) {
            output << "  Usage: " << QualifiedMcpUsage(tool) << "\n";
        }
    }
    if (!runtime_error.empty()) {
        output << "Warning: Partial MCP tool discovery failure: " << runtime_error << "\n";
    }

    result.success = !tools.empty();
    result.output = output.str();
    if (tools.empty()) {
        result.error = runtime_error.empty() ? "No discoverable MCP tools." : runtime_error;
    }
    MarkExecution(result, "McpClient", "list_tools", started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteMcpServers() const {
    const auto started_at = std::chrono::steady_clock::now();
    const auto servers = mcp_client_.ListServerStates();

    ToolResult result;
    std::ostringstream output;
    output << "=== MCP Servers (" << servers.size() << ") ===\n";
    for (const auto& server : servers) {
        output << server.name << " [" << server.transport << "]"
               << " status=" << server.status << "\n";
        output << "  Location: " << server.location << "\n";
        if (!server.message.empty()) {
            output << "  Note: " << server.message << "\n";
        }
    }

    result.success = true;
    result.output = output.str();
    MarkExecution(result, "McpClient", "list_servers", started_at);
    return result;
}

ToolResult ToolDispatcher::ExecuteMcpCall(const std::string& tool_name,
                                          const std::string& arguments,
                                          bool permission_approved) const {
    if (!IsDemoMcpTool(tool_name)) {
        const auto request = EvaluateMcpRisk(permission_manager_, tool_name, arguments);
        if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
            return NeedPermissionResult(request);
        }
    }

    const auto started_at = std::chrono::steady_clock::now();
    const auto call_result = mcp_client_.CallTool(tool_name, arguments);

    ToolResult result;
    result.success = call_result.success;
    if (call_result.success) {
        result.output = "=== MCP Call: " + tool_name + " ===\n";
        result.output +=
            call_result.output.empty() ? "MCP tool finished with no output." : call_result.output;
    }
    result.error = call_result.error;
    MarkExecution(result, "McpClient", "tool=" + tool_name + ", arguments=" + arguments,
                  started_at);
    return result;
}

ToolResult ToolDispatcher::ExecutePwd() const {

    ToolResult result;
    result.success = true;
    result.output = "Current directory: " + shell_working_directory_.string();
    return result;
}

ToolResult ToolDispatcher::ExecuteList(const std::string& path) const {




    const auto started_at = std::chrono::steady_clock::now();

    ToolResult result;
    std::error_code ec;
    namespace fs = std::filesystem;

    fs::path target = fs::absolute(fs::path(path), ec);
    if (ec) {
        result.error = "Failed to resolve path: " + ec.message();
        return result;
    }

    if (!fs::exists(target, ec) || ec) {
        result.error = "Path does not exist: " + target.string();
        return result;
    }

    if (!fs::is_directory(target, ec) || ec) {
        result.error = "Not a directory: " + target.string();
        return result;
    }

    std::ostringstream output;
    output << "📁 " << target.string() << "\n\n";

    for (const auto& entry : fs::directory_iterator(target, ec)) {
        if (ec) break;

        std::string name = entry.path().filename().string();
        bool is_dir = entry.is_directory(ec);

        if (is_dir) {
            output << "  📁 " << name << "\n";
        } else {
            auto size = entry.file_size(ec);
            output << "  📄 " << name;
            if (!ec && size > 0) {
                output << " (" << size << " bytes)";
            }
            output << "\n";
        }
    }

    if (ec) {
        result.error = "Error reading directory: " + ec.message();
        return result;
    }

    result.success = true;
    result.output = output.str();
    MarkExecution(result, "ListTool", "path=" + path, started_at);
    return result;
}

}  // namespace devops::tools
