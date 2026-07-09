#pragma once

#include <string>

#include "logging/ExecutionLog.h"
#include "logging/LogEvent.h"

namespace devops::logging {
class Logger {
   public:
    explicit Logger(std::string log_path = "logs/execution.log");
    void LogUserInput(const std::string& task_id, const std::string& input);
    void LogStateChange(const std::string& task_id, const std::string& from, const std::string& to);
    void LogToolResult(const std::string& task_id, const std::string& summary, bool success);
    void LogToolExecution(const std::string& task_id, const std::string& tool_name,
                          const std::string& params, long long duration_ms);
    void LogPermissionRequired(const std::string& task_id, const std::string& action,
                               const std::string& target, const std::string& risk,
                               const std::string& reason);
    void LogError(const std::string& task_id, const std::string& error);
    const ExecutionLog& Events() const;

   private:
    void Log(const std::string& task_id, const std::string& type, const std::string& message);
    void AppendToFile(const LogEvent& event) const;

    std::string log_path_;
    ExecutionLog execution_log_;
};

}  // namespace devops::logging
