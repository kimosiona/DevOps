#include "tools/ToolDispatcher.h"

#include <sstream>
#include <string>

#include "permission/RiskLevel.h"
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

devops::tools::ToolResult PermissionDeniedResult(
    const devops::permission::ConfirmResult& permission_result) {
    devops::tools::ToolResult result;
    result.success = false;
    result.error = "Permission denied: " + permission_result.message;
    return result;
}

}  // namespace

namespace devops::tools {

ToolResult ToolDispatcher::Execute(const std::string& input) const {
    std::string path;
    if (TryParseReadCommand(input, path)) {
        return ExecuteRead(path);
    }

    std::string content;
    if (TryParseWriteCommand(input, path, content)) {
        return ExecuteWrite(path, content);
    }

    std::string command;
    if (TryParseShellCommand(input, command)) {
        return ExecuteShell(command);
    }

    ToolResult result;
    result.error = "Unknown command: " + input;
    return result;
}

ToolResult ToolDispatcher::ExecuteRead(const std::string& path) const {
    const auto permission = permission_manager_.ConfirmAction("file_read", path);
    if (!permission.allowed) {
        return PermissionDeniedResult(permission);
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

ToolResult ToolDispatcher::ExecuteWrite(const std::string& path, const std::string& content) const {
    const auto permission = permission_manager_.ConfirmAction("file_write", path);
    if (!permission.allowed) {
        return PermissionDeniedResult(permission);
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

ToolResult ToolDispatcher::ExecuteShell(const std::string& command) const {
    const auto permission = permission_manager_.ConfirmAction("shell_exec", command);
    if (!permission.allowed) {
        return PermissionDeniedResult(permission);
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

}  // namespace devops::tools
