#include "tools/ToolDispatcher.h"

#include <sstream>
#include <string>

#include "storage/HistoryStorage.h"
#include "storage/ReplayService.h"
#include "tools/FileEditTool.h"
#include "tools/FileReadTool.h"
#include "tools/FileWriteTool.h"
#include "tools/ShellTool.h"

namespace {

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
    const std::string trimmed = Trim(input);
    const std::string prefix = "write ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    std::istringstream stream(trimmed.substr(prefix.size()));
    stream >> path;
    if (path.empty()) {
        return false;
    }

    std::string remaining;
    std::getline(stream, remaining);
    content = Trim(remaining);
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

bool TryParseReplayCommand(const std::string& input, std::string& task_id) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "replay ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    task_id = Trim(trimmed.substr(prefix.size()));
    return !task_id.empty();
}

devops::tools::ToolResult NeedPermissionResult(
    const devops::permission::PermissionRequest& request) {
    devops::tools::ToolResult result;
    result.need_permission = true;
    result.permission_request = request;
    result.error = "Permission required: " + request.reason;
    return result;
}

}  // namespace

namespace devops::tools {

ToolResult ToolDispatcher::Execute(const std::string& input, bool permission_approved) const {
    std::string path;

    if (input == "history") {
        return ExecuteHistory();
    }

    std::string task_id;
    if (TryParseReplayCommand(input, task_id)) {
        return ExecuteReplay(task_id);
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

    FileReadTool file_read_tool;
    const auto read_result = file_read_tool.Read(path);

    ToolResult result;
    result.success = read_result.success;
    if (read_result.success) {
        result.output = "FileReadTool read: " + path + "\n\n" + read_result.content;
    } else {
        result.error = "FileReadTool failed: " + read_result.error;
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteWrite(const std::string& path, const std::string& content,
                                        bool permission_approved) const {
    const auto request = permission_manager_.EvaluateRisk("file_write", path);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    FileWriteTool file_write_tool;
    const auto write_result = file_write_tool.Write(path, content);

    ToolResult result;
    result.success = write_result.success;
    if (write_result.success) {
        result.output = "FileWriteTool wrote: " + path;
    } else {
        result.error = "FileWriteTool failed: " + write_result.error;
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteEdit(const std::string& path, const std::string& old_text,
                                       const std::string& new_text,
                                       bool permission_approved) const {
    const auto request = permission_manager_.EvaluateRisk("file_edit", path);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    FileEditTool file_edit_tool;
    const auto edit_result = file_edit_tool.Replace(path, old_text, new_text);

    ToolResult result;
    result.success = edit_result.success;
    if (edit_result.success) {
        result.output = "FileEditTool updated: " + path;
    } else {
        result.error = "FileEditTool failed: " + edit_result.error;
    }
    return result;
}

ToolResult ToolDispatcher::ExecuteShell(const std::string& command,
                                        bool permission_approved) const {
    const auto request = permission_manager_.EvaluateRisk("shell_exec", command);
    if (!permission_manager_.IsAutoApproved(request) && !permission_approved) {
        return NeedPermissionResult(request);
    }

    ShellTool shell_tool;
    const auto shell_result = shell_tool.Execute(command);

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
        output << "  [" << task.id << "] " << task.input << " → " << agent::ToString(task.status)
               << "\n";
    }
    result.output = output.str();
    result.success = true;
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

}  // namespace devops::tools
