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
            
        }
        
        
    }
}