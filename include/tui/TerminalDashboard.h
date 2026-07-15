#pragma once

#include "tui/TuiDashboard.h"

namespace devops::tui {

class TerminalDashboard final : public TuiDashboard {
   public:
    explicit TerminalDashboard(bool colors_enabled = true)
        : colors_enabled_(colors_enabled) {}

    DashboardFrame Render(const TuiDashboardViewModel& view_model,
                          const TerminalSize& terminal_size) const override;
    DashboardAction MapInput(const std::string& input) const override;

    static TerminalSize DetectTerminalSize();

   private:
    bool colors_enabled_ = true;
};

}  // namespace devops::tui
