#include "tui/TerminalDashboard.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "permission/RiskLevel.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace {

constexpr std::size_t kMinimumWidth = 40;
constexpr std::size_t kWideLayoutWidth = 100;
constexpr std::size_t kPanelRows = 6;

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

std::string ToLowerAscii(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char value) {
        return static_cast<char>(std::tolower(value));
    });
    return text;
}

struct Utf8Unit {
    std::size_t bytes = 1;
    char32_t codepoint = 0;
};

Utf8Unit DecodeUtf8(const std::string& text, std::size_t offset) {
    const auto first = static_cast<unsigned char>(text[offset]);
    if (first < 0x80) {
        return {1, first};
    }

    std::size_t bytes = 0;
    char32_t codepoint = 0;
    if ((first & 0xE0) == 0xC0) {
        bytes = 2;
        codepoint = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        bytes = 3;
        codepoint = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        bytes = 4;
        codepoint = first & 0x07;
    } else {
        return {1, first};
    }

    if (offset + bytes > text.size()) {
        return {1, first};
    }
    for (std::size_t index = 1; index < bytes; ++index) {
        const auto continuation = static_cast<unsigned char>(text[offset + index]);
        if ((continuation & 0xC0) != 0x80) {
            return {1, first};
        }
        codepoint = (codepoint << 6) | (continuation & 0x3F);
    }
    return {bytes, codepoint};
}

bool IsCombining(char32_t codepoint) {
    return (codepoint >= 0x0300 && codepoint <= 0x036F) ||
           (codepoint >= 0x1AB0 && codepoint <= 0x1AFF) ||
           (codepoint >= 0x1DC0 && codepoint <= 0x1DFF) ||
           (codepoint >= 0x20D0 && codepoint <= 0x20FF) ||
           (codepoint >= 0xFE00 && codepoint <= 0xFE0F) ||
           (codepoint >= 0xFE20 && codepoint <= 0xFE2F) ||
           (codepoint >= 0xE0100 && codepoint <= 0xE01EF);
}

bool IsWide(char32_t codepoint) {
    return codepoint >= 0x1100 &&
           (codepoint <= 0x115F || codepoint == 0x2329 || codepoint == 0x232A ||
            (codepoint >= 0x2E80 && codepoint <= 0xA4CF && codepoint != 0x303F) ||
            (codepoint >= 0xAC00 && codepoint <= 0xD7A3) ||
            (codepoint >= 0xF900 && codepoint <= 0xFAFF) ||
            (codepoint >= 0xFE10 && codepoint <= 0xFE19) ||
            (codepoint >= 0xFE30 && codepoint <= 0xFE6F) ||
            (codepoint >= 0xFF00 && codepoint <= 0xFF60) ||
            (codepoint >= 0xFFE0 && codepoint <= 0xFFE6) ||
            (codepoint >= 0x1F300 && codepoint <= 0x1FAFF) ||
            (codepoint >= 0x20000 && codepoint <= 0x3FFFD));
}

std::size_t CodepointWidth(char32_t codepoint) {
    if (codepoint == 0 || IsCombining(codepoint)) {
        return 0;
    }
    return IsWide(codepoint) ? 2 : 1;
}

std::size_t TextWidth(const std::string& text) {
    std::size_t width = 0;
    for (std::size_t offset = 0; offset < text.size();) {
        const Utf8Unit unit = DecodeUtf8(text, offset);
        width += CodepointWidth(unit.codepoint);
        offset += unit.bytes;
    }
    return width;
}

std::string PrefixForWidth(const std::string& text, std::size_t maximum_width) {
    std::size_t width = 0;
    std::size_t offset = 0;
    while (offset < text.size()) {
        const Utf8Unit unit = DecodeUtf8(text, offset);
        const std::size_t unit_width = CodepointWidth(unit.codepoint);
        if (width + unit_width > maximum_width) {
            break;
        }
        width += unit_width;
        offset += unit.bytes;
    }
    return text.substr(0, offset);
}

std::string StripTerminalControls(const std::string& text) {
    std::string clean;
    for (std::size_t offset = 0; offset < text.size();) {
        const auto value = static_cast<unsigned char>(text[offset]);
        if (value == 0x1B && offset + 1 < text.size() && text[offset + 1] == '[') {
            offset += 2;
            while (offset < text.size()) {
                const auto sequence = static_cast<unsigned char>(text[offset++]);
                if (sequence >= 0x40 && sequence <= 0x7E) {
                    break;
                }
            }
            continue;
        }
        if (value == '\t') {
            clean += "    ";
            ++offset;
            continue;
        }
        if (value < 0x20 || value == 0x7F) {
            ++offset;
            continue;
        }

        const Utf8Unit unit = DecodeUtf8(text, offset);
        clean.append(text, offset, unit.bytes);
        offset += unit.bytes;
    }
    return clean;
}

std::string Truncate(const std::string& text, std::size_t width) {
    if (TextWidth(text) <= width) {
        return text;
    }
    if (width <= 3) {
        return PrefixForWidth(text, width);
    }
    return PrefixForWidth(text, width - 3) + "...";
}

std::string Pad(const std::string& text, std::size_t width) {
    const std::string value = Truncate(StripTerminalControls(text), width);
    return value + std::string(width - TextWidth(value), ' ');
}

std::vector<std::string> SplitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> WindowLines(const std::vector<std::string>& lines,
                                     std::size_t offset, std::size_t maximum) {
    std::vector<std::string> visible;
    if (lines.empty() || maximum == 0) {
        return visible;
    }

    const std::size_t start = std::min(offset, lines.size() - 1);
    const std::size_t end = std::min(lines.size(), start + maximum);
    visible.insert(visible.end(), lines.begin() + static_cast<std::ptrdiff_t>(start),
                   lines.begin() + static_cast<std::ptrdiff_t>(end));
    if (end < lines.size() && !visible.empty()) {
        visible.back() += "  [more]";
    }
    return visible;
}

std::string PanelTitle(const std::string& title, std::size_t width) {
    if (width < 4) {
        return std::string(width, '-');
    }
    const std::string label = " " + title + " ";
    const std::size_t label_width = TextWidth(label);
    if (label_width >= width - 2) {
        return "+" + Truncate(label, width - 2) + "+";
    }
    return "+" + label + std::string(width - label_width - 2, '-') + "+";
}

std::vector<std::string> MakePanel(const std::string& title,
                                   const std::vector<std::string>& content,
                                   std::size_t width, std::size_t maximum_rows,
                                   std::size_t offset = 0) {
    width = std::max<std::size_t>(width, 4);
    std::vector<std::string> panel;
    panel.push_back(PanelTitle(title, width));

    auto rows = WindowLines(content, offset, maximum_rows);
    if (rows.empty()) {
        rows.push_back("(empty)");
    }
    for (const auto& row : rows) {
        panel.push_back("|" + Pad(row, width - 2) + "|");
    }
    panel.push_back("+" + std::string(width - 2, '-') + "+");
    return panel;
}

void AppendPanel(devops::tui::DashboardFrame& frame,
                 const std::vector<std::string>& panel) {
    frame.insert(frame.end(), panel.begin(), panel.end());
}

void AppendSideBySide(devops::tui::DashboardFrame& frame,
                      const std::vector<std::string>& left,
                      const std::vector<std::string>& right,
                      std::size_t left_width, std::size_t right_width) {
    const std::size_t row_count = std::max(left.size(), right.size());
    for (std::size_t row = 0; row < row_count; ++row) {
        const std::string left_line =
            row < left.size() ? left[row] : std::string(left_width, ' ');
        const std::string right_line =
            row < right.size() ? right[row] : std::string(right_width, ' ');
        frame.push_back(left_line + " " + right_line);
    }
}

std::string StatusMarker(devops::tui::ViewStatus status) {
    switch (status) {
        case devops::tui::ViewStatus::Pending:
            return "[ ]";
        case devops::tui::ViewStatus::Running:
            return "[>]";
        case devops::tui::ViewStatus::Done:
            return "[x]";
        case devops::tui::ViewStatus::Failed:
            return "[!]";
    }
    return "[ ]";
}

std::string PanelName(devops::tui::DashboardPanel panel) {
    switch (panel) {
        case devops::tui::DashboardPanel::Plan:
            return "plan";
        case devops::tui::DashboardPanel::Conversation:
            return "conversation";
        case devops::tui::DashboardPanel::ToolTimeline:
            return "tools";
        case devops::tui::DashboardPanel::Diff:
            return "diff";
        case devops::tui::DashboardPanel::Diagnostics:
            return "diagnostics";
    }
    return "conversation";
}

std::vector<std::string> BuildPlanLines(const devops::tui::TuiDashboardViewModel& model) {
    std::vector<std::string> lines;
    for (const auto& step : model.task.plan_steps) {
        lines.push_back(StatusMarker(step.status) + " " + step.title);
    }
    return lines;
}

std::vector<std::string> BuildToolLines(const devops::tui::TuiDashboardViewModel& model) {
    std::vector<std::string> lines;
    for (const auto& call : model.task.tool_calls) {
        std::ostringstream line;
        line << StatusMarker(call.status) << " " << call.tool_name;
        if (!call.arguments.empty()) {
            line << " (" << call.arguments << ")";
        }
        if (call.duration_ms > 0) {
            line << " [" << call.duration_ms << "ms]";
        }
        lines.push_back(line.str());
    }
    return lines;
}

std::vector<std::string> BuildOutputLines(const devops::tui::TuiDashboardViewModel& model) {
    if (!model.task.error.empty()) {
        return SplitLines("ERROR: " + model.task.error);
    }
    return SplitLines(model.task.output);
}

std::vector<std::string> BuildRuntimeLines(const devops::tui::TuiDashboardViewModel& model) {
    std::ostringstream identity;
    identity << "provider="
             << (model.runtime.provider.empty() ? "n/a" : model.runtime.provider);
    identity << "  model=" << (model.runtime.model.empty() ? "n/a" : model.runtime.model);
    if (model.runtime.current_round > 0) {
        identity << "  round=" << model.runtime.current_round << "/"
                 << model.runtime.max_rounds;
    } else {
        identity << "  round=n/a";
    }

    std::ostringstream activity;
    activity << "context=" << model.runtime.context_chars << " chars";
    activity << "  elapsed=" << model.runtime.elapsed_ms << "ms";
    activity << "  network="
             << (model.runtime.network_status.empty() ? "unknown"
                                                       : model.runtime.network_status);
    activity << "  focus=" << PanelName(model.focused_panel);
    return {identity.str(), activity.str()};
}

std::vector<std::string> BuildPermissionLines(
    const devops::tui::PermissionPromptView& permission) {
    return {
        "action: " + permission.request.action,
        "target: " + permission.request.target,
        "risk: " + devops::permission::ToString(permission.request.risk_level),
        "reason: " + permission.request.reason,
        "approve with y/yes; anything else denies",
    };
}

bool IsPanelBottom(const std::string& line) {
    return !line.empty() && line.front() == '+' && line.back() == '+' &&
           std::all_of(line.begin(), line.end(), [](char value) {
               return value == '+' || value == '-' || value == ' ';
           });
}

devops::tui::DashboardFrame FitHeight(devops::tui::DashboardFrame frame,
                                      std::size_t width, std::size_t height) {
    if (height == 0 || frame.size() <= height) {
        return frame;
    }
    if (height == 1) {
        return {Truncate("[dashboard clipped]", width)};
    }

    // Permission and runtime are the critical tail. Preserve their complete
    // panels and clip only at an earlier panel boundary when the terminal is
    // tall enough. This avoids leaving an open border around the prompt.
    std::size_t tail_start = frame.size() - std::min<std::size_t>(4, frame.size());
    for (std::size_t row = 0; row < frame.size(); ++row) {
        if (frame[row].find("+ RUNTIME ") == 0) {
            tail_start = row;
            break;
        }
    }
    for (std::size_t row = 0; row < tail_start; ++row) {
        if (frame[row].find("+ PERMISSION REQUIRED ") == 0) {
            tail_start = row;
            break;
        }
    }

    const std::size_t tail_rows = frame.size() - tail_start;
    if (tail_rows + 1 < height) {
        const std::size_t prefix_budget = height - tail_rows - 1;
        std::size_t prefix_rows = 0;
        for (std::size_t row = 0; row < tail_start && row < prefix_budget; ++row) {
            if (IsPanelBottom(frame[row])) {
                prefix_rows = row + 1;
            }
        }

        devops::tui::DashboardFrame clipped(frame.begin(),
                                             frame.begin() + prefix_rows);
        clipped.push_back(Truncate("[dashboard clipped; use :up/:down to scroll]", width));
        clipped.insert(clipped.end(), frame.begin() + tail_start, frame.end());
        return clipped;
    }

    // Very small terminals may not fit the complete permission panel. Retain
    // the runtime status bar and a clipping hint as a final fallback.
    const std::size_t footer_rows = std::min<std::size_t>(4, height - 1);
    devops::tui::DashboardFrame footer(
        frame.end() - static_cast<std::ptrdiff_t>(footer_rows), frame.end());
    frame.resize(height - footer_rows);
    frame.back() = Truncate("[dashboard clipped; use :up/:down to scroll]", width);
    frame.insert(frame.end(), footer.begin(), footer.end());
    return frame;
}

}  // namespace

namespace devops::tui {

DashboardFrame TerminalDashboard::Render(const TuiDashboardViewModel& view_model,
                                         const TerminalSize& terminal_size) const {
    const std::size_t width = std::max(terminal_size.width, kMinimumWidth);
    DashboardFrame frame;

    std::ostringstream project;
    project << (view_model.task.project.name.empty() ? "AI Coding Agent"
                                                      : view_model.task.project.name);
    if (!view_model.task.project.branch.empty()) {
        project << "  branch=" << view_model.task.project.branch;
    }
    if (view_model.task.project.modified_files > 0) {
        project << "  modified=" << view_model.task.project.modified_files;
    }
    std::vector<std::string> project_lines = {project.str()};
    if (!view_model.task.project.path.empty()) {
        project_lines.push_back(view_model.task.project.path);
    }
    AppendPanel(frame, MakePanel("PROJECT", project_lines, width, 2));

    const auto plan_lines = BuildPlanLines(view_model);
    const auto tool_lines = BuildToolLines(view_model);
    if (width >= kWideLayoutWidth) {
        const std::size_t left_width = (width - 1) / 2;
        const std::size_t right_width = width - left_width - 1;
        AppendSideBySide(frame,
                         MakePanel("PLAN", plan_lines, left_width, kPanelRows,
                                   view_model.scroll_offset),
                         MakePanel("TOOL TIMELINE", tool_lines, right_width, kPanelRows,
                                   view_model.scroll_offset),
                         left_width, right_width);
    } else {
        AppendPanel(frame,
                    MakePanel("PLAN", plan_lines, width, kPanelRows, view_model.scroll_offset));
        AppendPanel(frame, MakePanel("TOOL TIMELINE", tool_lines, width, kPanelRows,
                                     view_model.scroll_offset));
    }

    AppendPanel(frame, MakePanel("OUTPUT", BuildOutputLines(view_model), width, kPanelRows,
                                 view_model.scroll_offset));

    if (!view_model.task.diff.empty()) {
        AppendPanel(frame, MakePanel("DIFF", SplitLines(view_model.task.diff), width, kPanelRows,
                                     view_model.scroll_offset));
    }

    if (view_model.diagnostics.visible) {
        std::vector<std::string> diagnostic_lines;
        diagnostic_lines.push_back(StatusMarker(view_model.diagnostics.status) + " " +
                                   view_model.diagnostics.title);
        diagnostic_lines.insert(diagnostic_lines.end(), view_model.diagnostics.findings.begin(),
                                view_model.diagnostics.findings.end());
        AppendPanel(frame, MakePanel("CI DIAGNOSIS", diagnostic_lines, width, kPanelRows,
                                     view_model.scroll_offset));
    }

    if (view_model.permission.visible) {
        AppendPanel(frame, MakePanel("PERMISSION REQUIRED",
                                     BuildPermissionLines(view_model.permission), width,
                                     kPanelRows));
    }

    AppendPanel(frame, MakePanel("RUNTIME", BuildRuntimeLines(view_model), width, 2));
    return FitHeight(std::move(frame), width, terminal_size.height);
}

DashboardAction TerminalDashboard::MapInput(const std::string& input) const {
    DashboardAction action;
    const std::string command = ToLowerAscii(Trim(input));
    if (command.empty()) {
        return action;
    }
    if (command == ":tab" || command == ":next") {
        action.kind = DashboardActionKind::FocusNext;
    } else if (command == ":backtab" || command == ":previous") {
        action.kind = DashboardActionKind::FocusPrevious;
    } else if (command == ":up") {
        action.kind = DashboardActionKind::ScrollUp;
    } else if (command == ":down") {
        action.kind = DashboardActionKind::ScrollDown;
    } else if (command == ":diff") {
        action.kind = DashboardActionKind::ToggleDiff;
    } else if (command == ":approve") {
        action.kind = DashboardActionKind::ApprovePermission;
    } else if (command == ":deny") {
        action.kind = DashboardActionKind::DenyPermission;
    } else if (command == ":cancel") {
        action.kind = DashboardActionKind::CancelTask;
    } else if (command == ":quit") {
        action.kind = DashboardActionKind::Quit;
    } else {
        action.kind = DashboardActionKind::Submit;
        action.text = input;
    }
    return action;
}

TerminalSize TerminalDashboard::DetectTerminalSize() {
    TerminalSize size;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        size.width = static_cast<std::size_t>(info.srWindow.Right - info.srWindow.Left + 1);
        size.height = static_cast<std::size_t>(info.srWindow.Bottom - info.srWindow.Top + 1);
    }
#else
    struct winsize value {};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &value) == 0) {
        if (value.ws_col > 0) {
            size.width = value.ws_col;
        }
        if (value.ws_row > 0) {
            size.height = value.ws_row;
        }
    }
#endif
    return size;
}

}  // namespace devops::tui
