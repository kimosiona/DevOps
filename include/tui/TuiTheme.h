#pragma once

#include <string>

#include "tui/Colors.h"

namespace devops::tui {

struct TuiTheme {
    // 状态颜色
    static std::string Success() {
        return Color::Green;
    }
    static std::string Error() {
        return Color::BrightRed;
    }
    static std::string Warning() {
        return Color::Yellow;
    }
    static std::string Info() {
        return Color::Cyan;
    }
    static std::string Muted() {
        return Color::Gray;
    }
    static std::string Running() {
        return Color::BrightGreen;
    }
    static std::string Pending() {
        return Color::Gray;
    }
    static std::string Failed() {
        return Color::BrightRed;
    }
    static std::string Done() {
        return Color::Green;
    }

    static std::string Reset() {
        return Color::Reset;
    }

    // 边框
    static std::string Border() {
        return Color::Gray;
    }
    static std::string Title() {
        return Color::BrightGreen;
    }
};

}  // namespace devops::tui