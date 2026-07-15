#pragma once

#include "tui/TuiDashboard.h"

namespace devops::tui {

class TerminalDashboard final : public TuiDashboard {
   public:
    DashboardFrame Render(const TuiDashboardViewModel& view_model,
                          const TerminalSize& terminal_size) const override;
    DashboardAction MapInput(const std::string& input) const override;

    static TerminalSize DetectTerminalSize();
};

}  // namespace devops::tui
