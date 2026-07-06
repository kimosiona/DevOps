#include "agent/Agent.h"

#include <sstream>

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
    output << "Received task: " << task.input << "\n";
    output << "This is the first agent loop. Tool calls will be added later.";

    task.result = output.str();
    task.status = TaskStatus::Done;
    return task;
}

}  // namespace devops::agent
