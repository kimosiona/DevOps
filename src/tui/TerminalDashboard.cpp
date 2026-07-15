#include "tui/TerminalDashboard.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "permission/RiskLevel.h"
#include "tui/Colors.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace {

constexpr std::size_t kMinimumWidth = 40;
constexpr std::size_t kWideLayoutWidth = 100;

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

std::vector<std::string> WrapLine(const std::string& text, std::size_t width) {
    const std::string clean = StripTerminalControls(text);
    if (clean.empty() || width == 0) {
        return {clean};
    }

    std::vector<std::string> wrapped;
    std::size_t offset = 0;
    while (offset < clean.size()) {
        const std::string remaining = clean.substr(offset);
        std::string part = PrefixForWidth(remaining, width);
        if (part.empty()) {
            break;
        }

        std::size_t consumed = part.size();
        if (consumed < remaining.size()) {
            const std::size_t word_break = part.find_last_of(' ');
            if (word_break != std::string::npos && word_break > 0 &&
                TextWidth(part.substr(0, word_break)) >= width / 2) {
                part = part.substr(0, word_break);
                consumed = word_break + 1;
                while (consumed < remaining.size() && remaining[consumed] == ' ') {
                    ++consumed;
                }
            }
        }
        wrapped.push_back(part);
        offset += consumed;
    }
    if (wrapped.empty()) {
        wrapped.push_back("");
    }
    return wrapped;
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
                                     std::size_t offset) {
    std::vector<std::string> visible;
    if (lines.empty()) {
        return visible;
    }

    const std::size_t start = std::min(offset, lines.size() - 1);
    visible.insert(visible.end(), lines.begin() + static_cast<std::ptrdiff_t>(start),
                   lines.end());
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
                                   std::size_t width, std::size_t offset = 0) {
    width = std::max<std::size_t>(width, 4);
    std::vector<std::string> panel;
    panel.push_back(PanelTitle(title, width));

    auto rows = WindowLines(content, offset);
    if (rows.empty()) {
        rows.push_back("(empty)");
    }
    for (const auto& row : rows) {
        for (const auto& wrapped : WrapLine(row, width - 2)) {
            panel.push_back("|" + Pad(wrapped, width - 2) + "|");
        }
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
        identity << "  round=" << model.runtime.current_round;
        if (model.runtime.max_rounds > 0) {
            identity << "/" << model.runtime.max_rounds;
        }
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
    std::vector<std::string> lines = {
        "action: " + permission.request.action,
        "target: " + permission.request.target,
        "risk: " + devops::permission::ToString(permission.request.risk_level),
        "reason: " + permission.request.reason,
        "approve with y/yes; anything else denies",
    };
    if (!permission.diff.empty()) {
        lines.insert(lines.end() - 1, "review the proposed diff above before approval");
    }
    return lines;
}

bool IsPanelBottom(const std::string& line) {
    return !line.empty() && line.front() == '+' && line.back() == '+' &&
           std::all_of(line.begin(), line.end(), [](char value) {
               return value == '+' || value == '-' || value == ' ';
           });
}

enum class ThemeSection {
    None,
    Project,
    PlanAndTools,
    Output,
    Diff,
    Diagnostics,
    Permission,
    Runtime,
};

void ReplaceAll(std::string& text, const std::string& target,
                const std::string& replacement) {
    std::size_t position = 0;
    while ((position = text.find(target, position)) != std::string::npos) {
        text.replace(position, target.size(), replacement);
        position += replacement.size();
    }
}

ThemeSection DetectHeader(const std::string& line) {
    if (line.find("+ PROJECT ") == 0) {
        return ThemeSection::Project;
    }
    if (line.find("+ PLAN ") == 0 || line.find("+ TOOL TIMELINE ") == 0) {
        return ThemeSection::PlanAndTools;
    }
    if (line.find("+ OUTPUT ") == 0) {
        return ThemeSection::Output;
    }
    if (line.find("+ DIFF ") == 0) {
        return ThemeSection::Diff;
    }
    if (line.find("+ CI DIAGNOSIS ") == 0 || line.find("+ RED2GREEN CI RESCUE ") == 0) {
        return ThemeSection::Diagnostics;
    }
    if (line.find("+ PERMISSION REQUIRED ") == 0) {
        return ThemeSection::Permission;
    }
    if (line.find("+ RUNTIME ") == 0) {
        return ThemeSection::Runtime;
    }
    return ThemeSection::None;
}

std::string ColorizeHeader(const std::string& line, ThemeSection section) {
    using devops::tui::Color::Blue;
    using devops::tui::Color::Bold;
    using devops::tui::Color::BrightBlue;
    using devops::tui::Color::BrightGreen;
    using devops::tui::Color::BrightRed;
    using devops::tui::Color::BrightYellow;
    using devops::tui::Color::Cyan;
    using devops::tui::Color::Magenta;
    using devops::tui::Color::Reset;
    using devops::tui::Color::Yellow;

    if (section == ThemeSection::PlanAndTools) {
        const std::size_t tool_title = line.find("+ TOOL TIMELINE ");
        if (tool_title != std::string::npos) {
            if (tool_title == 0) {
                return Bold + Magenta + line + Reset;
            }
            return Bold + Cyan + line.substr(0, tool_title) + Reset + Bold + Magenta +
                   line.substr(tool_title) + Reset;
        }
    }

    std::string color = Cyan;
    switch (section) {
        case ThemeSection::Project:
            color = BrightBlue;
            break;
        case ThemeSection::PlanAndTools:
            color = Cyan;
            break;
        case ThemeSection::Output:
            color = BrightGreen;
            break;
        case ThemeSection::Diff:
            color = Yellow;
            break;
        case ThemeSection::Diagnostics:
            color = BrightYellow;
            break;
        case ThemeSection::Permission:
            color = BrightRed;
            break;
        case ThemeSection::Runtime:
            color = Blue;
            break;
        case ThemeSection::None:
            break;
    }
    return Bold + color + line + Reset;
}

std::string ColorizeContent(const std::string& line, ThemeSection section) {
    using namespace devops::tui;
    if (line.size() < 2 || line.front() != '|' || line.back() != '|') {
        return line;
    }

    const std::string inner = line.substr(1, line.size() - 2);
    const std::string trimmed = Trim(inner);
    std::string color;
    bool bold = false;

    if (section == ThemeSection::Project) {
        color = (!trimmed.empty() && (trimmed.front() == '/' || trimmed.front() == '~'))
                    ? Color::Gray
                    : Color::BrightBlue;
    } else if (section == ThemeSection::Output) {
        if (trimmed.rfind("ERROR:", 0) == 0) {
            color = Color::BrightRed;
            bold = true;
        } else if (trimmed.rfind("#", 0) == 0) {
            color = Color::Cyan;
            bold = true;
        } else if (!trimmed.empty() && trimmed.find_first_not_of('-') == std::string::npos) {
            color = Color::Gray;
        }
    } else if (section == ThemeSection::Diff) {
        if (trimmed.rfind("+", 0) == 0) {
            color = Color::BrightGreen;
        } else if (trimmed.rfind("-", 0) == 0) {
            color = Color::BrightRed;
        } else if (trimmed.rfind("@@", 0) == 0) {
            color = Color::Cyan;
        }
    } else if (section == ThemeSection::Permission) {
        color = trimmed.rfind("risk: high", 0) == 0 ? Color::BrightRed
                                                     : Color::Yellow;
        bold = trimmed.rfind("risk:", 0) == 0;
    } else if (section == ThemeSection::Diagnostics) {
        if (trimmed.find("[critical]") != std::string::npos) {
            color = Color::BrightRed;
            bold = true;
        } else if (trimmed.find("[error]") != std::string::npos) {
            color = Color::Red;
        } else if (trimmed.find("[warning]") != std::string::npos) {
            color = Color::Yellow;
        } else if (trimmed.find("[info]") != std::string::npos) {
            color = Color::Cyan;
        }
    } else if (section == ThemeSection::Runtime) {
        color = Color::Cyan;
    }

    std::string themed = Color::Gray + "|" + Color::Reset;
    if (!color.empty()) {
        themed += (bold ? Color::Bold : "") + color;
    }
    themed += inner;
    if (!color.empty()) {
        themed += Color::Reset;
    }
    themed += Color::Gray + "|" + Color::Reset;

    ReplaceAll(themed, "[x]", Color::Bold + Color::Green + "[x]" + Color::Reset);
    ReplaceAll(themed, "[>]", Color::Bold + Color::BrightYellow + "[>]" + Color::Reset);
    ReplaceAll(themed, "[!]", Color::Bold + Color::BrightRed + "[!]" + Color::Reset);
    ReplaceAll(themed, "[ ]", Color::Gray + "[ ]" + Color::Reset);
    ReplaceAll(themed, "(empty)", Color::Gray + "(empty)" + Color::Reset);

    if (section == ThemeSection::Runtime) {
        ReplaceAll(themed, "network=ready",
                   Color::Bold + Color::Green + "network=ready" + Color::Reset + Color::Cyan);
        ReplaceAll(themed, "network=waiting-permission",
                   Color::Bold + Color::Yellow + "network=waiting-permission" + Color::Reset +
                       Color::Cyan);
        ReplaceAll(themed, "network=degraded",
                   Color::Bold + Color::Yellow + "network=degraded" + Color::Reset +
                       Color::Cyan);
        ReplaceAll(themed, "network=error",
                   Color::Bold + Color::BrightRed + "network=error" + Color::Reset +
                       Color::Cyan);
    }
    return themed;
}

devops::tui::DashboardFrame ApplyColorTheme(devops::tui::DashboardFrame frame,
                                             bool colors_enabled) {
    if (!colors_enabled) {
        return frame;
    }

    ThemeSection section = ThemeSection::None;
    for (auto& line : frame) {
        const ThemeSection header = DetectHeader(line);
        if (header != ThemeSection::None) {
            section = header;
            line = ColorizeHeader(line, section);
        } else if (IsPanelBottom(line)) {
            line = devops::tui::Color::Gray + line + devops::tui::Color::Reset;
        } else {
            line = ColorizeContent(line, section);
        }
    }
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
    AppendPanel(frame, MakePanel("PROJECT", project_lines, width));

    const auto plan_lines = BuildPlanLines(view_model);
    const auto tool_lines = BuildToolLines(view_model);
    if (width >= kWideLayoutWidth) {
        const std::size_t left_width = (width - 1) / 2;
        const std::size_t right_width = width - left_width - 1;
        AppendSideBySide(frame,
                         MakePanel("PLAN", plan_lines, left_width,
                                   view_model.scroll_offset),
                         MakePanel("TOOL TIMELINE", tool_lines, right_width,
                                   view_model.scroll_offset),
                         left_width, right_width);
    } else {
        AppendPanel(frame, MakePanel("PLAN", plan_lines, width, view_model.scroll_offset));
        AppendPanel(frame,
                    MakePanel("TOOL TIMELINE", tool_lines, width, view_model.scroll_offset));
    }

    AppendPanel(frame, MakePanel("OUTPUT", BuildOutputLines(view_model), width,
                                 view_model.scroll_offset));

    if (!view_model.task.diff.empty()) {
        AppendPanel(frame, MakePanel("DIFF", SplitLines(view_model.task.diff), width,
                                     view_model.scroll_offset));
    }

    if (view_model.diagnostics.visible) {
        std::vector<std::string> diagnostic_lines;
        diagnostic_lines.push_back(StatusMarker(view_model.diagnostics.status) + " " +
                                   view_model.diagnostics.title);
        diagnostic_lines.insert(diagnostic_lines.end(), view_model.diagnostics.findings.begin(),
                                view_model.diagnostics.findings.end());
        AppendPanel(frame, MakePanel(view_model.diagnostics.heading, diagnostic_lines, width,
                                     view_model.scroll_offset));
    }

    if (view_model.permission.visible) {
        AppendPanel(frame, MakePanel("PERMISSION REQUIRED",
                                     BuildPermissionLines(view_model.permission), width));
    }

    AppendPanel(frame, MakePanel("RUNTIME", BuildRuntimeLines(view_model), width));
    return ApplyColorTheme(std::move(frame), colors_enabled_);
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
