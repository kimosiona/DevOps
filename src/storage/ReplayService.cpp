#include "storage/ReplayService.h"

#include <sstream>

#include "agent/Task.h"
#include "storage/HistoryStorage.h"

namespace devops::storage {

ReplayResult ReplayService::ReplayTask(const std::string& task_id) const {
    Storage storage;
    agent::Task task;

    ReplayResult result;
    if (!storage.LoadTask(task_id, task)) {
        result.error = "Replay failed: task not found: " + task_id;
        return result;
    }

    std::ostringstream output;
    output << "=== View-only replay: " << task.id << " ===\n";
    output << "Input: " << task.input << "\n";
    output << "Status: " << agent::ToString(task.status) << "\n";

    if (!task.result.empty()) {
        output << "Result:\n" << task.result << "\n";
    }

    if (!task.error.empty()) {
        output << "Error:\n" << task.error << "\n";
    }

    if (!task.steps.empty()) {
        output << "Steps:\n";
        for (const auto& step : task.steps) {
            output << "  - " << step << "\n";
        }
    }

    result.success = true;
    result.output = output.str();
    return result;
}

}  // namespace devops::storage
