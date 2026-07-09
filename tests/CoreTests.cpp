#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "agent/Agent.h"
#include "agent/Task.h"
#include "permission/PermissionManager.h"
#include "permission/RiskLevel.h"
#include "skills/SkillRegistry.h"
#include "storage/HistoryStorage.h"
#include "storage/ReplayService.h"
#include "tools/ToolDispatcher.h"

namespace {

int failures = 0;

void Check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::string ReadTextFile(const std::string& path) {
    std::ifstream file(path);
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

}  // namespace

int main() {
    namespace fs = std::filesystem;
    using devops::agent::Task;
    using devops::agent::TaskStatus;

    std::error_code error_code;
    fs::remove_all("data", error_code);
    fs::remove_all("logs", error_code);
    fs::remove("flow.txt", error_code);

    devops::tools::ToolDispatcher dispatcher;

    devops::skills::SkillRegistry skill_registry;
    const auto file_skill = skill_registry.Invoke("file_summary", "flow.txt");
    Check(file_skill.success, "file_summary skill should resolve");
    Check(file_skill.command == "read flow.txt",
          "file_summary skill should resolve through its executor");

    const auto shell_skill = skill_registry.Invoke("shell_command", "pwd");
    Check(shell_skill.success, "shell_command skill should resolve");
    Check(shell_skill.command == "shell pwd",
          "shell_command skill should resolve through its executor");

    const auto missing_skill_arguments = skill_registry.Invoke("file_summary", "");
    Check(!missing_skill_arguments.success, "skill should reject missing arguments");

    const auto empty_history = dispatcher.Execute("history");
    Check(empty_history.success, "empty history should be a successful command");
    Check(empty_history.output == "No history found.", "empty history should explain its state");

    const auto write = dispatcher.Execute("write flow.txt hello world");
    Check(write.success, "write should create a new file");

    const auto read_before = dispatcher.Execute("read flow.txt");
    Check(read_before.success, "read should open the created file");
    Check(read_before.output.find("hello world") != std::string::npos,
          "read should return file content");

    const auto edit_request = dispatcher.Execute("edit flow.txt hello => goodbye");
    Check(edit_request.need_permission, "editing an existing file should require permission");
    Check(edit_request.permission_request.risk_level == devops::permission::RiskLevel::High,
          "file editing should be high risk");

    const auto edit = dispatcher.Execute("edit flow.txt hello => goodbye", true);
    Check(edit.success, "approved edit should replace text");

    const auto read_after = dispatcher.Execute("read flow.txt");
    Check(read_after.output.find("goodbye world") != std::string::npos,
          "edited content should be readable");

    devops::permission::PermissionManager permission_manager;
    const auto dangerous_shell = permission_manager.EvaluateRisk("shell_exec", "rm -rf temp");
    Check(dangerous_shell.risk_level == devops::permission::RiskLevel::High,
          "dangerous shell command should be high risk");
    Check(!permission_manager.IsAutoApproved(dangerous_shell),
          "high-risk shell command should not be auto-approved");
    const auto normal_shell = permission_manager.EvaluateRisk("shell_exec", "echo hello");
    Check(normal_shell.risk_level == devops::permission::RiskLevel::Medium,
          "normal shell command should remain medium risk");
    Check(permission_manager.IsAutoApproved(normal_shell),
          "medium-risk shell command should stay auto-approved");
    const auto windows_path =
        permission_manager.EvaluateRisk("file_write", "C:/Windows/System32/demo.txt");
    Check(windows_path.risk_level == devops::permission::RiskLevel::High,
          "Windows protected paths should be high risk");
    const auto macos_path = permission_manager.EvaluateRisk("file_write", "/System/demo.txt");
    Check(macos_path.risk_level == devops::permission::RiskLevel::High,
          "macOS protected paths should be high risk");
    const auto shell_sensitive_path =
        permission_manager.EvaluateRisk("shell_exec", "type C:/Windows/System32/drivers/etc/hosts");
    Check(shell_sensitive_path.risk_level == devops::permission::RiskLevel::High,
          "shell commands mentioning protected paths should be high risk");

    {
        std::ofstream config("permission-test-rules.json");
        config << "{\n"
               << "  \"dangerous_commands\": [\"erase-me\"],\n"
               << "  \"protected_paths\": [\"/custom-secret\"],\n"
               << "  \"require_confirmation_for\": [\"execute_shell\"]\n"
               << "}\n";
    }
    devops::permission::PermissionManager configured_manager("permission-test-rules.json");
    const auto configured_shell =
        configured_manager.EvaluateRisk("shell_exec", "erase-me workspace");
    Check(configured_shell.risk_level == devops::permission::RiskLevel::High,
          "custom dangerous command from permissions.json should be high risk");
    const auto configured_path =
        configured_manager.EvaluateRisk("file_read", "/custom-secret/token.txt");
    Check(configured_path.risk_level == devops::permission::RiskLevel::Medium,
          "custom protected path from permissions.json should be medium risk for reads");

    devops::storage::Storage storage;
    Task stored_task;
    stored_task.id = "task-42";
    stored_task.input = "read flow.txt";
    stored_task.status = TaskStatus::Done;
    stored_task.result = "stored result";
    stored_task.steps = {"Task created", "Running task"};
    Check(storage.SaveTask(stored_task), "history should save a task");

    const auto history = dispatcher.Execute("history");
    Check(history.success, "history should list saved tasks");
    Check(history.output.find("task-42") != std::string::npos,
          "history list should include task id");
    Check(history.output.find("status=done") != std::string::npos,
          "history list should include task status");
    Check(history.output.find("input=read flow.txt") != std::string::npos,
          "history list should include task input");

    const auto history_detail = dispatcher.Execute("history task-42");
    Check(history_detail.success, "history detail should load a single task");
    Check(history_detail.output.find("=== Task: task-42 ===") != std::string::npos,
          "history detail should show a task header");
    Check(history_detail.output.find("stored result") != std::string::npos,
          "history detail should include the stored result");

    devops::storage::ReplayService replay_service;
    const auto replay = replay_service.ReplayTask("task-42");
    Check(replay.success, "replay should find a saved task");
    Check(replay.output.find("stored result") != std::string::npos,
          "replay should include the saved result");
    Check(replay.output.find("View-only replay") != std::string::npos,
          "replay should be labeled as view-only");

    const auto rerun = dispatcher.Execute("rerun task-42");
    Check(rerun.success, "rerun should execute the original task input");
    Check(rerun.output.find("Re-run task-42") != std::string::npos,
          "rerun output should identify the source task");
    Check(rerun.output.find("FileReadTool read: flow.txt") != std::string::npos,
          "rerun should include fresh execution output");

    const auto clear_history = dispatcher.Execute("history clear");
    Check(clear_history.success, "history clear should succeed");
    Check(dispatcher.Execute("history").output == "No history found.",
          "history should be empty after clearing");

    devops::agent::Agent logging_agent;
    auto logged_task = logging_agent.CreateTask("read flow.txt");
    logged_task = logging_agent.RunTask(logged_task);
    const auto execution_log = ReadTextFile("logs/execution.log");
    Check(execution_log.find("\"type\":\"tool_execution\"") != std::string::npos,
          "execution log should record tool execution events");
    Check(execution_log.find("tool=FileReadTool") != std::string::npos,
          "execution log should record tool name");
    Check(execution_log.find("params=path=flow.txt") != std::string::npos,
          "execution log should record tool parameters");
    Check(execution_log.find("duration_ms=") != std::string::npos,
          "execution log should record execution duration");

    devops::agent::Agent agent;
    auto denied_task = agent.CreateTask("shell rm -rf temp");
    denied_task = agent.RunTask(denied_task);
    Check(denied_task.status == TaskStatus::NeedPermission,
          "dangerous command should pause for permission");
    denied_task = agent.DenyPermission(denied_task);
    Check(denied_task.status == TaskStatus::Failed, "denied task should fail");

    Task loaded_denied_task;
    Check(storage.LoadTask(denied_task.id, loaded_denied_task),
          "denied task should remain in history");
    Check(loaded_denied_task.error == "Permission denied by user.",
          "denial reason should be persisted");

    fs::remove("flow.txt", error_code);
    fs::remove("permission-test-rules.json", error_code);
    fs::remove_all("data", error_code);
    fs::remove_all("logs", error_code);

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }

    std::cout << "All core tests passed\n";
    return 0;
}
