#pragma once

#include <string>
#include <vector>
#include "tui/TuiViewModel.h"

namespace devops::tui {

using RenderLines = std::vector<std::string>;

class TuiRenderer {
public:
    TuiRenderer();

    // 主入口：渲染整个界面
    RenderLines Render(const TuiViewModel& vm);

    
    int GetTerminalWidth() const;

private:
    RenderLines RenderProjectPanel(const ProjectView& project) const;
    RenderLines RenderPlanPanel(const std::vector<PlanStepView>& plan) const;
    RenderLines RenderToolCallPanel(const std::vector<ToolCallView>& calls) const;
    RenderLines RenderOutputPanel(const std::string& output, const std::string& error) const;
    RenderLines RenderInputPanel(const std::string& input) const;
    RenderLines RenderDiffPanel(const std::string& diff) const;

    // 工具函数
    std::string Truncate(const std::string& text, size_t max_width) const;
    std::string PadRight(const std::string& text, size_t width) const;
    std::string Repeat(char ch, size_t count) const;
    std::string GetStatusIcon(ViewStatus status) const;
    std::string GetStatusColor(ViewStatus status) const;
};

}  // namespace devops::tui