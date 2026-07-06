#include "agent/Task.h"

#include <sstream>

namespace devops::agent
{
    std::string ToString(TaskStatus status)
    {
        switch(status)
        {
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
}

Task Agent::CreateTask(const std::string & input)
{
    
}