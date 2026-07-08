#include "agent/Agent.h"

#include "storage/HistoryStorage.h"
#include <string>

namespace {

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

}  // namespace

namespace devops::agent {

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

    context_.AddUserInput(input);
    return task;
}

Task Agent::RunTask(Task task, bool permission_approved) {
    task.status = TaskStatus::Planning;
    task.steps.push_back("Planning task");
    task.need_permission = false;

    const std::string input = Trim(task.input);

    if (input.empty()) {
        task.status = TaskStatus::Failed;
        task.error = "Input is empty";
        context_.AddAgentOutput(task.error);
        storage_.SaveTask(task);
        return task;
    }

    task.status = TaskStatus::Running;
    task.steps.push_back("Running task");

    if (input == "help") {
        task.result =
            "Commands: help, read <file>, write <file> <text>, shell <command>, "
            "run <command>, exit";
        task.status = TaskStatus::Done;
    } else {
        const auto result = tool_dispatcher_.Execute(input, permission_approved);

        if (result.need_permission) {
            task.status = TaskStatus::NeedPermission;
            task.need_permission = true;
            task.permission_request = result.permission_request;
            task.error = result.error;
        } else if (result.success) {
            task.result = result.output;
            task.status = TaskStatus::Done;
        } else {
            task.error = result.error;
            task.status = TaskStatus::Failed;
        }
    }

    if (task.status == TaskStatus::Done) {
        context_.AddAgentOutput(task.result);
    } else if (task.status != TaskStatus::NeedPermission) {
        context_.AddAgentOutput(task.error);
    }

    storage_.SaveTask(task);


    return task;
}

}  // namespace devops::agent
