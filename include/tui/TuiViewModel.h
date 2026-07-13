#pragma once

#include <string>
#include <vector>

namespace devops::tui {

enum class ViewStatus { Pending, Running, Done, Failed };

struct ProjectView {
    std::string name;
    std::string path;
    std::string branch;
    int modified_files = 0;
};

struct PlanStepView {
    std::string title;
    ViewStatus status = ViewStatus::Pending;
};

struct ToolCallView {
    std::string tool_name;
    std::string arguments;
    ViewStatus status = ViewStatus::Pending;
    long long duration_ms = 0;
};

struct TuiViewModel {
    ProjectView project;
    std::vector<PlanStepView> plan_steps;
    std::vector<ToolCallView> tool_calls;

    std::string diff;
    std::string output;
    std::string error;
    std::string input;
};

}  // namespace devops::tui
