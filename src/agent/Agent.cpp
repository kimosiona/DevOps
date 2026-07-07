#include "agent/Agent.h"

#include <cctype>
#include <sstream>
#include <string>

#include "tools/FileReadTool.h"

namespace {

std::string Trim(const std::string& text)
{
    const auto start = text.find_first_not_of(" \t\n\r");
    if(start == std::string::npos)
    {
        return "";
    } 
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

bool TryParseReadCommand(const std::string& input, std::string& path)
{
    const std::string trimmed = Trim(input);
    const std::string prefix = "read ";

    if(trimmed.rfind(prefix, 0) != 0)
    {
        return false;      
    }

    path = Trim(trimmed.substr(prefix.size()));
    return !path.empty();
}

}  // namespace

namespace devops::agent {

std::string ToString(TaskStatus status)
{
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

Task Agent::CreateTask(const std::string& input)
{
    Task task;
    task.id = "task-" + std::to_string(next_task_id_++);
    task.input = input;
    task.status = TaskStatus::Waiting;
    task.steps.push_back("Task created");

    context_.AddUserInput(input);
    return task;
}

Task Agent::RunTask(Task task)
{
    task.status = TaskStatus::Planning;
    task.steps.push_back("Planning task");

    const std::string input = Trim(task.input);

    if(task.input.empty())
    {
        task.status = TaskStatus::Failed;
        task.error = "Input is empty";
        context_.AddAgentOutput(task.error);
        return task;
    }

    task.status = TaskStatus::Running;
    task.steps.push_back("Running task");

    if(input == "help")
    {
        task.result = "Commands: help, read <file>, exit";
        task.status = TaskStatus::Done;
    }
    else 
    {
        std::string path;
        if (TryParseReadCommand(input, path)) 
        {
            task.result = "Read command recognized: " + path +
                          "\nWaiting for ToolDispatcher implementation.";
            task.status = TaskStatus::Done;
        } 
        else 
        {
            task.status = TaskStatus::Failed;
            task.error = "Unknown command: " + input;
        }
    }

    if(task.status == TaskStatus::Done)
    {
        context_.AddAgentOutput(task.result);
    }
    else
    {
        context_.AddAgentOutput(task.error);
    }

    return task;
}

}  // namespace devops::agent
