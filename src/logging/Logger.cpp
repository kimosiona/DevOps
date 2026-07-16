#include "logging/Logger.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

#include "logging/LogEvent.h"
#include "runtime/RuntimePaths.h"

namespace devops::logging {
namespace {
std::string CurrentTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);

    std::ostringstream output;
    output << std::put_time(std::localtime(&time), "%Y-%m-%d %H:%M:%S");
    return output.str();
}

std::string EscapeJson(const std::string& value) {
    std::string escaped;
    for (char c : value) {
        switch (c) {
            case '\\':
                escaped += "\\\\";
                break;
            case '"':
                escaped += "\\\"";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped += c;
                break;
        }
    }
    return escaped;
}

}  // namespace

Logger::Logger(std::string log_path) {
    if (log_path == "logs/execution.log") {
        log_path = runtime::ResolveStateFile("execution.log", log_path).string();
    }
    log_path_ = std::move(log_path);
}

void Logger::LogUserInput(const std::string& task_id, const std::string& input) {
    Log(task_id, "user_input", input);
}

void Logger::LogStateChange(const std::string& task_id, const std::string& from,
                            const std::string& to) {
    Log(task_id, "state_change", from + " -> " + to);
}

void Logger::LogToolResult(const std::string& task_id, const std::string& summary, bool success) {
    Log(task_id, success ? "tool_success" : "tool_failure", summary);
}

void Logger::LogToolExecution(const std::string& task_id, const std::string& tool_name,
                              const std::string& params, long long duration_ms) {
    Log(task_id, "tool_execution",
        "tool=" + tool_name + ", params=" + params +
            ", duration_ms=" + std::to_string(duration_ms));
}

void Logger::LogPermissionRequired(const std::string& task_id, const std::string& action,
                                   const std::string& target, const std::string& risk,
                                   const std::string& reason) {
    Log(task_id, "permission_required",
        "action=" + action + ", target=" + target + ", risk=" + risk + ", reason=" + reason);
}

void Logger::LogError(const std::string& task_id, const std::string& error) {
    Log(task_id, "error", error);
}

const ExecutionLog& Logger::Events() const {
    return execution_log_;
}

void Logger::Log(const std::string& task_id, const std::string& type, const std::string& message) {
    LogEvent event;
    event.task_id = task_id;
    event.type = type;
    event.message = message;
    event.timestamp = CurrentTimestamp();

    execution_log_.AddEvent(event);
    AppendToFile(event);
}

void Logger::AppendToFile(const LogEvent& event) const {
    const std::filesystem::path path(log_path_);

    if (!path.parent_path().empty()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    std::ofstream file(path, std::ios::app);
    if (!file.is_open()) {
        return;
    }

    file << "{"
         << "\"timestamp\":\"" << EscapeJson(event.timestamp) << "\","
         << "\"task_id\":\"" << EscapeJson(event.task_id) << "\","
         << "\"type\":\"" << EscapeJson(event.type) << "\","
         << "\"message\":\"" << EscapeJson(event.message) << "\""
         << "}";
    file << std::endl;
}
}  // namespace devops::logging
