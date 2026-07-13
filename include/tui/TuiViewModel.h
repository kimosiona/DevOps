#pragma once

#include <string>
#include <vector>
#include "agent/Task.h"
#include "tools/ToolResult.h"

namespace devops::tui {

enum class ViewStepStatus {
    Pending,
    Running,
    Done,
    Failed
};

struct ProjectView {
    std::string name;           // 项目名称
    std::string path;           // 当前工作目录
    std::string branch;         // Git 分支（暂空）
    int modified_files = 0;     // 修改文件数（暂空）
};

struct PlanStepView {
    std::string title;
    ViewStepStatus status = ViewStepStatus::Pending;
};

struct ToolCallView {
    std::string tool_name;
    std::string arguments;
    std::string status;         
    long long duration_ms = 0;
};

struct TuiViewModel {
    ProjectView project;
    std::vector<PlanStepView> plan;
    std::vector<ToolCallView> tool_calls;
    std::string diff;           // 原始 diff 文本（后续由 DiffRenderer 处理）
    std::string output;         // 任务输出
    std::string error;          // 错误信息
    std::string input;          // 当前输入（显示在底部）
    bool has_error = false;
};

}  // namespace devops::tui