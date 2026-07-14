#pragma once

#include <string>
#include <vector>

#include "tui/TuiTheme.h"
#include "tui/TuiViewModel.h"

namespace devops::tui {

using RenderLines = std::vector<std::string>;

class TuiRenderer {
   public:
    explicit TuiRenderer(const TuiTheme& theme = TuiTheme());

    // 主入口：把 ViewModel 渲染成行数组
    RenderLines Render(const TuiViewModel& view_model);

    int GetTerminalWidth() const;

   private:
    TuiTheme theme_;

    RenderLines RenderProjectPanel(const ProjectView& project) const;
    RenderLines RenderPlanPanel(const std::vector<PlanStepView>& plan) const;
    RenderLines RenderToolCallPanel(const std::vector<ToolCallView>& tool_calls) const;
    RenderLines RenderOutputPanel(const std::string& output, const std::string& error) const;
    RenderLines RenderInputPanel(const std::string& input) const;
    RenderLines RenderDiffPanel(const std::string& diff) const;

    std::string Truncate(const std::string& text, size_t max_width) const;
    std::string Repeat(char ch, size_t count) const;
};

}  // namespace devops::tui
