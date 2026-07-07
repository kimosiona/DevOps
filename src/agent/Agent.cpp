#include "agent/Agent.h"

#include <sstream>
#include <string>

#include "tools/FileReadTool.h"
#include "tools/FileWriteTool.h"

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

bool TryParseWriteCommand(const std::string& input, std::string& path, std::string& content)
{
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

    if(input.empty())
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
            tools::FileReadTool file_read_tool;
            const auto result = file_read_tool.Read(path);

            if(result.success)
            {
                task.result = "FileReadTool read: " + path + "\n\n" + result.content;
                task.status = TaskStatus::Done;
            }
            else
            {
                task.status = TaskStatus::Failed;
                task.error = "FileReadTool failed: " + result.error;
            }
        } 
        else 
        {
            std::string write_path;
            std::string write_content;
            if (TryParseWriteCommand(input, write_path, write_content))
            {
                tools::FileWriteTool file_write_tool;
                const auto result = file_write_tool.Write(write_path, write_content);

                if(result.success)
                {
                    task.result = "FileWriteTool wrote: " + write_path;
                    task.status = TaskStatus::Done;
                }
                else
                {
                    task.status = TaskStatus::Failed;
                    task.error = "FileWriteTool failed: " + result.error;
                }
            }
            else
            {
                task.status = TaskStatus::Failed;
                task.error = "Unknown command: " + input;
            }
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
