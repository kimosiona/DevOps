#pragma once

#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace devops::tui {

namespace Color {
    const std::string Reset   = "\033[0m";
    const std::string Red     = "\033[31m";
    const std::string Green   = "\033[32m";
    const std::string Yellow  = "\033[33m";
    const std::string Blue    = "\033[34m";
    const std::string Magenta = "\033[35m";
    const std::string Cyan    = "\033[36m";
    const std::string White   = "\033[37m";
    const std::string Gray    = "\033[90m";
    const std::string Brown = "\033[38;2;228;163;45m";

    const std::string BrightRed    = "\033[91m";
    const std::string BrightGreen  = "\033[92m";
    const std::string BrightYellow = "\033[93m";
    const std::string BrightBlue   = "\033[94m";

    const std::string Bold      = "\033[1m";
    const std::string Underline = "\033[4m";

    inline bool EnableVirtualTerminalColors() {
#ifdef _WIN32
        SetConsoleCP(CP_UTF8);
        SetConsoleOutputCP(CP_UTF8);

        const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output == INVALID_HANDLE_VALUE || output == nullptr) {
            return false;
        }

        DWORD mode = 0;
        if (!GetConsoleMode(output, &mode)) {
            return false;
        }

        const DWORD color_mode = mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        if (color_mode == mode) {
            return true;
        }

        return SetConsoleMode(output, color_mode) != 0;
#else
        return true;
#endif
    }
}

}  // namespace devops::tui
