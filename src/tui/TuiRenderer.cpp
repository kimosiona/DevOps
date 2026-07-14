#include "tui/TuiRenderer.h"
#include "tui/Colors.h"

#include <iomanip>
#include <sstream>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace devops::tui {

TuiRenderer::TuiRenderer() {}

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

std::string TuiRenderer::GetStatusIcon(ViewStatus status) const {
    switch (status) {
        case ViewStatus::Pending: return "○";
        case ViewStatus::Running: return "●";
        case ViewStatus::Done:    return "✓";
        case ViewStatus::Failed:  return "✗";
    }
    return "?";
}

std::string TuiRenderer::GetStatusColor(ViewStatus status) const {
    switch (status) {
        case ViewStatus::Pending: return Color::Gray;
        case ViewStatus::Running: return Color::BrightGreen;
        case ViewStatus::Done:    return Color::Green;
        case ViewStatus::Failed:  return Color::BrightRed;
    }
    return Color::Reset;
}

RenderLines TuiRenderer::Render(const TuiViewModel& vm) {
    RenderLines lines;
    int width = GetTerminalWidth();
    if (width < 40) width = 40;

    // 顶部分隔线
    lines.push_back(Color::Gray + Repeat('=', width) + Color::Reset);

    // Project 面板
    auto project_lines = RenderProjectPanel(vm.project);
    lines.insert(lines.end(), project_lines.begin(), project_lines.end());
    lines.push_back(Color::Gray + Repeat('-', width) + Color::Reset);

    // Plan 面板
    auto plan_lines = RenderPlanPanel(vm.plan_steps);
    lines.insert(lines.end(), plan_lines.begin(), plan_lines.end());
    lines.push_back(Color::Gray + Repeat('-', width) + Color::Reset);

    // Tool Calls 面板
    auto tool_lines = RenderToolCallPanel(vm.tool_calls);
    lines.insert(lines.end(), tool_lines.begin(), tool_lines.end());
    lines.push_back(Color::Gray + Repeat('-', width) + Color::Reset);

    // Output 面板
    auto output_lines = RenderOutputPanel(vm.output, vm.error);
    lines.insert(lines.end(), output_lines.begin(), output_lines.end());
    lines.push_back(Color::Gray + Repeat('-', width) + Color::Reset);

    // Input 面板
    auto input_lines = RenderInputPanel(vm.input);
    lines.insert(lines.end(), input_lines.begin(), input_lines.end());

    return lines;
}

RenderLines TuiRenderer::RenderProjectPanel(const ProjectView& project) const {
    RenderLines lines;
    int width = GetTerminalWidth();

    std::ostringstream line;
    line << Color::BrightGreen << "📁 " << Color::Reset;
    line << (project.name.empty() ? "AI Coding Agent" : project.name);

    if (!project.branch.empty()) {
        line << "  " << Color::Gray << "[" << project.branch << "]" << Color::Reset;
    }

    if (project.modified_files > 0) {
        line << "  " << Color::Yellow << "✎ " << project.modified_files << " modified"
             << Color::Reset;
    }

    lines.push_back(line.str());
    return lines;
}

RenderLines TuiRenderer::RenderPlanPanel(const std::vector<PlanStepView>& plan) const {
    RenderLines lines;
    if (plan.empty()) {
        lines.push_back(Color::Gray + "  (No plan steps)" + Color::Reset);
        return lines;
    }

    for (const auto& step : plan) {
        std::ostringstream line;
        std::string icon = GetStatusIcon(step.status);
        std::string color = GetStatusColor(step.status);
        line << "  " << color << icon << " " << Color::Reset << step.title;
        lines.push_back(line.str());
    }
    return lines;
}

RenderLines TuiRenderer::RenderToolCallPanel(const std::vector<ToolCallView>& calls) const {
    RenderLines lines;
    if (calls.empty()) {
        lines.push_back(Color::Gray + "  (No tool calls)" + Color::Reset);
        return lines;
    }

    for (const auto& call : calls) {
        std::ostringstream line;
        std::string icon = GetStatusIcon(call.status);
        std::string color = GetStatusColor(call.status);
        line << "  " << color << icon << " " << Color::Reset << call.tool_name;

        if (!call.arguments.empty()) {
            line << " " << Color::Gray << "(" << call.arguments << ")" << Color::Reset;
        }

        if (call.duration_ms > 0) {
            line << " " << Color::Gray << "[" << call.duration_ms << "ms]" << Color::Reset;
        }

        lines.push_back(line.str());
    }
    return lines;
}

RenderLines TuiRenderer::RenderOutputPanel(const std::string& output, const std::string& error) const {
    RenderLines lines;
    int width = GetTerminalWidth();
    if (width < 40) width = 40;

    if (!error.empty()) {
        lines.push_back(Color::BrightRed + "Error: " + Color::Reset + error);
    } else if (!output.empty()) {
        std::istringstream stream(output);
        std::string line;
        while (std::getline(stream, line)) {
            lines.push_back(line);
        }
    } else {
        lines.push_back(Color::Gray + "  (No output)" + Color::Reset);
    }
    return lines;
}

RenderLines TuiRenderer::RenderInputPanel(const std::string& input) const {
    RenderLines lines;
    std::string prompt = Color::BrightGreen + "agent> " + Color::Reset;
    lines.push_back(prompt + input);
    return lines;
}

RenderLines TuiRenderer::RenderDiffPanel(const std::string& diff) const {
    RenderLines lines;
    if (diff.empty()) {
        lines.push_back(Color::Gray + "  (No diff)" + Color::Reset);
        return lines;
    }
    // 简单显示，先不做复杂 Diff 渲染
    lines.push_back(Color::Gray + "  (Diff rendering coming soon)" + Color::Reset);
    return lines;
}



std::string TuiRenderer::Truncate(const std::string& text, size_t max_width) const {
    if (text.length() <= max_width) return text;
    return text.substr(0, max_width - 3) + "...";
}

std::string TuiRenderer::PadRight(const std::string& text, size_t width) const {
    if (text.length() >= width) return text;
    return text + std::string(width - text.length(), ' ');
}

std::string TuiRenderer::Repeat(char ch, size_t count) const {
    return std::string(count, ch);
}

}  // namespace devops::tui