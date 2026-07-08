#pragma once

#include <vector>

#include "logging/LogEvent.h"

namespace devops::logging {
class ExecutionLog {
   public:
    void AddEvent(const LogEvent& event);
    const std::vector<LogEvent>& Events() const;
    void Clear();

   private:
    std::vector<LogEvent> events_;
};
}  // namespace devops::logging
