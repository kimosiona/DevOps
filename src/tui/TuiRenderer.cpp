#include "tui/TuiRenderer.h"

#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace devops::tui {

TuiRenderer::TuiRenderer(const TuiTheme& theme) : theme_(theme) {}

int TuiRenderer::GetTerminalWidth() const {
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
        return csbi.dwSize.X;
    }
    return 80;
#else
    struct winsize w;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0) {
        return w.ws_col;
    }
    return 80;
#endif
}

RenderLines TuiRenderer::Render(const TuiViewModel& view_model) {
    RenderLines lines;

    int width = GetTerminalWidth();
    if (width < 40) width = 40;

    lines.push_back(theme_.Border() + Repeat('=', width) + theme_.Reset());

    auto project_lines = RenderProjectPanel(view_model.project);
    lines.insert(lines.end(), project_lines.begin(), project_lines.end());
    lines.push_back(theme_.Border() + Repeat('-', width) + theme_.Reset());

    auto plan_lines = RenderPlanPanel(view_model.plan_steps);
    lines.insert(lines.end(), plan_lines.begin(), plan_lines.end());
    lines.push_back(theme_.Border() + Repeat('-', width) + theme_.Reset());

    auto tool_lines = RenderToolCallPanel(view_model.tool_calls);
    lines.insert(lines.end(), tool_lines.begin(), tool_lines.end());
    lines.push_back(theme_.Border() + Repeat('-', width) + theme_.Reset());

    auto output_lines = RenderOutputPanel(view_model.output, view_model.error);
    lines.insert(lines.end(), output_lines.begin(), output_lines.end());
    lines.push_back(theme_.Border() + Repeat('-', width) + theme_.Reset());

    auto input_lines = RenderInputPanel(view_model.input);
    lines.insert(lines.end(), input_lines.begin(), input_lines.end());

    return lines;
}

RenderLines TuiRenderer::RenderProjectPanel(const ProjectView& project) const {
    RenderLines lines;

    std::ostringstream info;
    info << theme_.Title() << "📁 " << theme_.Reset();
    info << (project.name.empty() ? "AI Agent" : project.name);
    if (!project.branch.empty()) {
        info << "  " << theme_.Muted() << "[" << project.branch << "]" << theme_.Reset();
    }
    if (project.modified_files > 0) {
        info << "  " << theme_.Warning() << "✎ " << project.modified_files << " modified"
             << theme_.Reset();
    }

    if (!project.path.empty()) {
        info << "  " << theme_.Muted() << project.path << theme_.Reset();
    }

    lines.push_back(info.str());
    return lines;
}

RenderLines TuiRenderer::RenderPlanPanel(const std::vector<PlanStepView>& plan) const {
    RenderLines lines;
    if (plan.empty()) {
        lines.push_back(theme_.Muted() + "  (No plan steps)" + theme_.Reset());
        return lines;
    }

    for (const auto& step : plan) {
        std::ostringstream line;
        switch (step.status) {
            case ViewStatus::Pending:
                line << theme_.Pending() << "  ○ " << theme_.Reset();
                break;
            case ViewStatus::Running:
                line << theme_.Running() << "  ● " << theme_.Reset();
                break;
            case ViewStatus::Done:
                line << theme_.Done() << "  ✓ " << theme_.Reset();
                break;
            case ViewStatus::Failed:
                line << theme_.Failed() << "  ✗ " << theme_.Reset();
                break;
        }
        line << step.title;
        lines.push_back(line.str());
    }
    return lines;
}

RenderLines TuiRenderer::RenderToolCallPanel(const std::vector<ToolCallView>& tool_calls) const {
    RenderLines lines;
    if (tool_calls.empty()) {
        lines.push_back(theme_.Muted() + "  (No tool calls)" + theme_.Reset());
        return lines;
    }

    for (const auto& call : tool_calls) {
        std::ostringstream line;
        switch (call.status) {
            case ViewStatus::Pending:
                line << theme_.Pending() << "  ○ " << theme_.Reset();
                break;
            case ViewStatus::Running:
                line << theme_.Running() << "  ● " << theme_.Reset();
                break;
            case ViewStatus::Done:
                line << theme_.Done() << "  ✓ " << theme_.Reset();
                break;
            case ViewStatus::Failed:
                line << theme_.Failed() << "  ✗ " << theme_.Reset();
                break;
        }
        line << call.tool_name;
        if (!call.arguments.empty()) {
            line << " " << theme_.Muted() << "(" << call.arguments << ")" << theme_.Reset();
        }
        if (call.duration_ms > 0) {
            line << " " << theme_.Muted() << "[" << call.duration_ms << "ms]" << theme_.Reset();
        }
        lines.push_back(line.str());
    }
    return lines;
}

RenderLines TuiRenderer::RenderOutputPanel(const std::string& output,
                                           const std::string& error) const {
    RenderLines lines;
    int width = GetTerminalWidth();
    if (width < 40) width = 40;

    if (!error.empty()) {
        lines.push_back(theme_.Error() + "Error: " + theme_.Reset() + Truncate(error, width - 10));
    } else if (!output.empty()) {
        std::istringstream stream(output);
        std::string line;
        while (std::getline(stream, line)) {
            lines.push_back("  " + Truncate(line, width - 4));
        }
    } else {
        lines.push_back(theme_.Muted() + "  (No output)" + theme_.Reset());
    }
    return lines;
}

RenderLines TuiRenderer::RenderInputPanel(const std::string& input) const {
    RenderLines lines;
    std::string prompt = theme_.Running() + "agent> " + theme_.Reset();
    std::string display = input.empty() ? " " : input;
    lines.push_back(prompt + display);
    return lines;
}

RenderLines TuiRenderer::RenderDiffPanel(const std::string& diff) const {
    RenderLines lines;
    if (diff.empty()) {
        lines.push_back(theme_.Muted() + "  (No diff)" + theme_.Reset());
        return lines;
    }
    std::istringstream stream(diff);
    std::string line;
    while (std::getline(stream, line)) {
        lines.push_back(line);
    }
    return lines;
}

std::string TuiRenderer::Truncate(const std::string& text, size_t max_width) const {
    if (text.length() <= max_width || max_width < 4) return text;
    return text.substr(0, max_width - 3) + "...";
}

std::string TuiRenderer::Repeat(char ch, size_t count) const {
    return std::string(count, ch);
}  // namespace devops::tui

}  // namespace devops::tui
