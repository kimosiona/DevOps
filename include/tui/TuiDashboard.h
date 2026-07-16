#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "permission/PermissionRequest.h"
#include "tui/TuiViewModel.h"

namespace devops::tui {

// Shared contract for the next TUI dashboard. Producers fill this model;
// renderers only read it and must not call Agent or ToolDispatcher directly.
enum class DashboardPanel { Plan, Conversation, ToolTimeline, Diff, Diagnostics };

enum class DashboardActionKind {
    None,
    Submit,
    FocusNext,
    FocusPrevious,
    ScrollUp,
    ScrollDown,
    ToggleDiff,
    ApprovePermission,
    DenyPermission,
    CancelTask,
    Quit
};

struct DashboardAction {
    DashboardActionKind kind = DashboardActionKind::None;
    std::string text;
};

struct TerminalSize {
    std::size_t width = 80;
    std::size_t height = 24;
};

struct RuntimeView {
    std::string provider;
    std::string model;
    std::string network_status;
    int current_round = 0;
    int max_rounds = 0;
    std::size_t context_chars = 0;
    long long elapsed_ms = 0;
};

struct PermissionPromptView {
    bool visible = false;
    permission::PermissionRequest request{};
    std::string diff;
};

struct DiagnosticSummaryView {
    bool visible = false;
    ViewStatus status = ViewStatus::Pending;
    std::string heading = "CI DIAGNOSIS";
    std::string title;
    std::vector<std::string> findings;
};

struct TuiDashboardViewModel {
    // Reuse the current stable task/project/plan/tool/output contract.
    TuiViewModel task;
    RuntimeView runtime;
    PermissionPromptView permission;
    DiagnosticSummaryView diagnostics;
    DashboardPanel focused_panel = DashboardPanel::Conversation;
    std::size_t scroll_offset = 0;
};

using DashboardFrame = std::vector<std::string>;

class TuiDashboard {
   public:
    virtual ~TuiDashboard() = default;

    // Render must be deterministic for the same model and terminal size.
    virtual DashboardFrame Render(const TuiDashboardViewModel& view_model,
                                  const TerminalSize& terminal_size) const = 0;

    // Converts a raw input/key sequence into a controller action. It must not
    // execute the action or mutate project state.
    virtual DashboardAction MapInput(const std::string& input) const = 0;
};

}  // namespace devops::tui
