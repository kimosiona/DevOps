#include "logging/ExecutionLog.h"

#include <vector>

#include "logging/LogEvent.h"

namespace devops::logging {
void ExecutionLog::AddEvent(const LogEvent& event) {
    events_.push_back(event);
}

const std::vector<LogEvent>& ExecutionLog::Events() const {
    return events_;
}

void ExecutionLog::Clear() {
    events_.clear();
}
}  // namespace devops::logging
