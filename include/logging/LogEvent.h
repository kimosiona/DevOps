#pragma once

#include <string>

namespace devops::logging {

struct LogEvent {
    std::string task_id;
    std::string type;
    std::string message;
    std::string timestamp;
};
}  // namespace devops::logging
