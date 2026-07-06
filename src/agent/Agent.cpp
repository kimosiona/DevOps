#include "agent/Agent.h"

#include <cctype>
#include <sstream>
#include <string>

#include "tools/FileReadTool.h"

namespace {

std::string Trim(const std::string& value)
{
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
        ++begin;
    }

    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
        --end;
    }

    return value.substr(begin, end - begin);
}

bool TryParseReadCommand(const std::string& input, std::string& path)
{
    const std::string command = "read";     //Upper character is not permitted
    //if input's size < 4, return 
    //and input.comare is comparing the first 4 characters with path, e.g. read
    if (input.size() < command.size() || input.compare(0, command.size(), command) != 0) {
        return false;
    }

    //when input is "read" only, return true
    if (input.size() == command.size()) {
        
        path.clear();
        return true;
    }

    if (!std::isspace(static_cast<unsigned char>(input[command.size()]))) {
        //if the 4th char isn't space return(reade, readw, e.g.)
        return false;
    }

    path = Trim(input.substr(command.size()));
    return true;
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
    }

    return "unknown";
}

Task Agent::CreateTask(const std::string& input)
{
    Task task;
    task.id = "task-" + std::to_string(next_task_id_++);
    task.input = input;
    task.status = TaskStatus::Waiting;
    return task;
}

Task Agent::RunTask(Task task)
{
    task.status = TaskStatus::Running;

    std::ostringstream output;
    std::string read_path;
    
    if (TryParseReadCommand(task.input, read_path)) {
        tools::FileReadTool file_read_tool;
        const auto result = file_read_tool.Read(read_path);

        if (!result.success) {
            task.status = TaskStatus::Failed;
            task.result = "FileReadTool failed: " + result.error;
            return task;
        }

        output << "FileReadTool read: " << read_path << "\n\n";
        output << result.content;

        task.result = output.str();
        task.status = TaskStatus::Done;
        return task;
    }

    output << "Received task: " << task.input << "\n";
    output << "No matching tool yet. Try: read README.md";

    task.result = output.str();
    task.status = TaskStatus::Done;
    return task;
}

}  // namespace devops::agent
