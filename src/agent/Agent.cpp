#include "agent/Agent.h"

#include <string>
#include <system_error>

#include "agent/Task.h"
#include "permission/RiskLevel.h"
#include "storage/HistoryStorage.h"
namespace {

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

int ParseTaskNumber(const std::string& task_id) {
    const std::string prefix = "task-";
    if (task_id.rfind(prefix, 0) != 0) {
        return 0;
    }

    try {
        return std::stoi(task_id.substr(prefix.size()));
    } catch (...) {
        return 0;
    }
}

bool IsContextCommand(const std::string& input) {
    const std::string trimmed = Trim(input);
    return trimmed == "context" || trimmed == "context clear";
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

bool TryLoadContextRerunCommand(const std::string& input, devops::storage::Storage& storage,
                                devops::agent::Task& source_task) {
    std::string task_id;
    if (!TryParseRerunCommand(input, task_id)) {
        return false;
    }

    if (!storage.LoadTask(task_id, source_task)) {
        return false;
    }

    return IsContextCommand(source_task.input);
}

std::string BuildRerunOutput(const devops::agent::Task& source_task, const std::string& output) {
    return "=== Re-run " + source_task.id + " ===\nOriginal input: " + source_task.input + "\n\n" +
           output;
}

}  // namespace

namespace devops::agent {

Agent::Agent() {
    const auto tasks = storage_.LoadHistory();
    int max_task_id = 0;

    for (const auto& task : tasks) {
        const int number = ParseTaskNumber(task.id);
        if (number > max_task_id) {
            max_task_id = number;
        }
    }

    next_task_id_ = max_task_id + 1;
}

std::string ToString(TaskStatus status) {
    switch (status) {
        case TaskStatus::Waiting:
            return "waiting";
        case TaskStatus::Planning:
            return "planning";
        case TaskStatus::Running:
            return "running";
        case TaskStatus::Done:
            return "done";
        case TaskStatus::Failed:
            return "failed";
        case TaskStatus::NeedPermission:
            return "needPermission";
    }

    return "unknown";
}

Task Agent::CreateTask(const std::string& input) {
    Task task;
    task.id = "task-" + std::to_string(next_task_id_++);
    task.input = input;
    task.status = TaskStatus::Waiting;
    task.steps.push_back("Task created");

    Task context_rerun_source;
    const bool is_context_rerun = TryLoadContextRerunCommand(input, storage_, context_rerun_source);

    if (!IsContextCommand(input) && !is_context_rerun) {
        if (!context_.AddUserInput(input, task.id)) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
    }

    logger_.LogUserInput(task.id, input);
    logger_.LogStateChange(task.id, "none", ToString(task.status));
    return task;
}

Task Agent::RunTask(Task task, bool permission_approved) {
    logger_.LogStateChange(task.id, ToString((task.status)), "planning");
    task.status = TaskStatus::Planning;
    task.steps.push_back("Planning task");
    task.need_permission = false;

    const std::string input = Trim(task.input);
    std::string context_message_type = "text";
    Task context_rerun_source;
    const bool is_context_rerun = TryLoadContextRerunCommand(input, storage_, context_rerun_source);

    if (input.empty()) {
        task.status = TaskStatus::Failed;
        task.error = "Input is empty";
        if (!context_.AddAgentOutput(task.error, task.id, "error")) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
        storage_.SaveTask(task);
        return task;
    }

    task.status = TaskStatus::Running;
    task.steps.push_back("Running task");

    logger_.LogStateChange(task.id, "planning", "running");

    if (input == "help") {
        task.result =
            "Commands: help, read <file>, write <file> <text>, "
            "edit <file> <old> => <new>, shell <command>, history, "
            "history <task-id>, history clear, context, context clear, "
            "replay <task-id>, rerun <task-id>, web search <query>, "
            "mcp servers, mcp tools, "
            "mcp call <tool> [args], exit";
        task.status = TaskStatus::Done;
    } else if (input == "context") {
        context_.Load();
        if (context_.GetLastError().empty()) {
            task.result = context_.FormatMessages();
            task.status = TaskStatus::Done;
        } else {
            task.error = context_.GetLastError();
            task.status = TaskStatus::Failed;
        }
    } else if (input == "context clear") {
        if (context_.Clear()) {
            task.result = "Context cleared.";
            task.status = TaskStatus::Done;
        } else {
            task.error = "Context clear failed.";
            task.status = TaskStatus::Failed;
        }
    } else if (is_context_rerun) {
        const std::string source_input = Trim(context_rerun_source.input);
        if (source_input == "context") {
            context_.Load();
            if (context_.GetLastError().empty()) {
                task.result = BuildRerunOutput(context_rerun_source, context_.FormatMessages());
                task.status = TaskStatus::Done;
            } else {
                task.error = "Re-run " + context_rerun_source.id +
                             " failed for input: " + context_rerun_source.input + "\n" +
                             context_.GetLastError();
                task.status = TaskStatus::Failed;
            }
        } else {
            if (context_.Clear()) {
                task.result = BuildRerunOutput(context_rerun_source, "Context cleared.");
                task.status = TaskStatus::Done;
            } else {
                task.error = "Re-run " + context_rerun_source.id +
                             " failed for input: " + context_rerun_source.input +
                             "\nContext clear failed.";
                task.status = TaskStatus::Failed;
            }
        }
    } else {
        const auto result = tool_dispatcher_.Execute(input, permission_approved);

        if (result.need_permission) {
            task.status = TaskStatus::NeedPermission;
            task.need_permission = true;
            task.permission_request = result.permission_request;
            task.error = result.error;
            logger_.LogPermissionRequired(
                task.id, result.permission_request.action, result.permission_request.target,
                permission::ToString(result.permission_request.risk_level),
                result.permission_request.reason);
        } else if (result.success) {
            task.result = result.output;
            task.status = TaskStatus::Done;
            context_message_type = result.has_tool_execution ? "tool_result" : "text";
        } else {
            task.error = result.error;
            task.status = TaskStatus::Failed;
        }

        if (result.has_tool_execution) {
            logger_.LogToolExecution(task.id, result.tool_name, result.tool_params,
                                     result.duration_ms);
            task.steps.push_back("Tool executed: " + result.tool_name + " (" + result.tool_params +
                                 ", duration_ms=" + std::to_string(result.duration_ms) + ")");
        }
    }

    const bool should_record_context = !IsContextCommand(input) && !is_context_rerun;
    if (task.status == TaskStatus::Done && should_record_context) {
        if (!context_.AddAgentOutput(task.result, task.id, context_message_type)) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
        logger_.LogToolResult(task.id, task.result, true);
    } else if (task.status == TaskStatus::Done) {
        logger_.LogToolResult(task.id, task.result, true);
    } else if (task.status != TaskStatus::NeedPermission && should_record_context) {
        if (!context_.AddAgentOutput(task.error, task.id, "error")) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
        logger_.LogToolResult(task.id, task.error, false);
        logger_.LogError(task.id, task.error);
    } else if (task.status != TaskStatus::NeedPermission) {
        logger_.LogToolResult(task.id, task.error, false);
        logger_.LogError(task.id, task.error);
    }

    storage_.SaveTask(task);

    return task;
}

Task Agent::DenyPermission(Task task) {
    const std::string previous_status = ToString(task.status);
    task.status = TaskStatus::Failed;
    task.need_permission = false;
    task.error = "Permission denied by user.";
    task.steps.push_back("Permission denied");

    logger_.LogStateChange(task.id, previous_status, ToString(task.status));
    logger_.LogError(task.id, task.error);
    if (!context_.AddAgentOutput(task.error, task.id, "error")) {
        task.steps.push_back("Context warning: " + context_.GetLastError());
    }
    storage_.SaveTask(task);
    return task;
}

}  // namespace devops::agent
