#include "tui/LineEditor.h"

#include <cstdio>
#include <cwchar>
#include <iostream>
#include <utility>

#ifdef _WIN32
#include <conio.h>
#include <io.h>
#include <windows.h>
#else
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {

enum class InputKind { Text, Enter, Backspace, Tab, Cancel, EndOfInput, Ignore };

struct InputEvent {
    InputKind kind = InputKind::Ignore;
    std::string text;
};

void RedrawLine(const std::string& prompt, const std::string& line) {
    std::cout << "\r\033[2K" << prompt << line << std::flush;
}

#ifdef _WIN32

bool IsInteractiveInput() {
    return _isatty(_fileno(stdin)) != 0;
}

std::string WideToUtf8(const wchar_t* characters, int count) {
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, characters, count, nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }

    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, characters, count, result.data(), length, nullptr, nullptr);
    return result;
}

InputEvent ReadInputEvent() {
    const wint_t character = _getwch();
    if (character == WEOF) {
        return {InputKind::EndOfInput, {}};
    }
    if (character == 0 || character == 0xE0) {
        (void)_getwch();
        return {InputKind::Ignore, {}};
    }
    if (character == L'\r' || character == L'\n') {
        return {InputKind::Enter, {}};
    }
    if (character == L'\b' || character == 0x7F) {
        return {InputKind::Backspace, {}};
    }
    if (character == L'\t') {
        return {InputKind::Tab, {}};
    }
    if (character == 3) {
        return {InputKind::Cancel, {}};
    }
    if (character == 4 || character == 26) {
        return {InputKind::EndOfInput, {}};
    }
    if (character < 0x20) {
        return {InputKind::Ignore, {}};
    }

    wchar_t wide_characters[2] = {static_cast<wchar_t>(character), L'\0'};
    int count = 1;
    if (character >= 0xD800 && character <= 0xDBFF) {
        const wint_t low_surrogate = _getwch();
        if (low_surrogate < 0xDC00 || low_surrogate > 0xDFFF) {
            return {InputKind::Ignore, {}};
        }
        wide_characters[1] = static_cast<wchar_t>(low_surrogate);
        count = 2;
    }
    return {InputKind::Text, WideToUtf8(wide_characters, count)};
}

#else

bool IsInteractiveInput() {
    return isatty(STDIN_FILENO) != 0;
}

class RawTerminalMode {
   public:
    RawTerminalMode() {
        if (tcgetattr(STDIN_FILENO, &original_) != 0) {
            return;
        }

        termios raw = original_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        raw.c_iflag &= static_cast<tcflag_t>(~(ICRNL | IXON));
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        active_ = tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
    }

    ~RawTerminalMode() {
        if (active_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &original_);
        }
    }

    bool IsActive() const {
        return active_;
    }

   private:
    termios original_{};
    bool active_ = false;
};

void ConsumeEscapeSequence() {
    for (int index = 0; index < 8; ++index) {
        fd_set descriptors;
        FD_ZERO(&descriptors);
        FD_SET(STDIN_FILENO, &descriptors);
        timeval timeout{0, 10000};
        if (select(STDIN_FILENO + 1, &descriptors, nullptr, nullptr, &timeout) <= 0) {
            return;
        }

        unsigned char character = 0;
        if (read(STDIN_FILENO, &character, 1) != 1) {
            return;
        }
        if (character >= 0x40 && character <= 0x7E) {
            return;
        }
    }
}

InputEvent ReadInputEvent() {
    unsigned char character = 0;
    if (read(STDIN_FILENO, &character, 1) != 1) {
        return {InputKind::EndOfInput, {}};
    }
    if (character == '\r' || character == '\n') {
        return {InputKind::Enter, {}};
    }
    if (character == '\b' || character == 0x7F) {
        return {InputKind::Backspace, {}};
    }
    if (character == '\t') {
        return {InputKind::Tab, {}};
    }
    if (character == 3) {
        return {InputKind::Cancel, {}};
    }
    if (character == 4) {
        return {InputKind::EndOfInput, {}};
    }
    if (character == 0x1B) {
        ConsumeEscapeSequence();
        return {InputKind::Ignore, {}};
    }
    if (character < 0x20) {
        return {InputKind::Ignore, {}};
    }
    return {InputKind::Text, std::string(1, static_cast<char>(character))};
}

#endif

}  // namespace

namespace devops::tui {

LineEditor::LineEditor(CompletionCallback completion_callback)
    : completion_callback_(std::move(completion_callback)) {}

bool LineEditor::EraseLastUtf8Character(std::string& value) {
    if (value.empty()) {
        return false;
    }

    std::size_t character_start = value.size() - 1;
    while (character_start > 0 &&
           (static_cast<unsigned char>(value[character_start]) & 0xC0U) == 0x80U) {
        --character_start;
    }
    value.erase(character_start);
    return true;
}

CompletionResult LineEditor::CompleteCommand(const std::string& line,
                                             const CompletionCallback& completion_callback) {
    CompletionResult result;
    result.line = line;
    if (line.empty() || line.find_first_of(" \t") != std::string::npos || !completion_callback) {
        return result;
    }

    result.matches = completion_callback(line);
    if (result.matches.size() == 1 && result.matches.front() != line) {
        result.line = result.matches.front();
        result.changed = true;
    }
    return result;
}

std::optional<std::string> LineEditor::ReadLine(const std::string& prompt) const {
    std::cout << prompt << std::flush;
    if (!IsInteractiveInput()) {
        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        return line;
    }

#ifndef _WIN32
    RawTerminalMode terminal_mode;
    if (!terminal_mode.IsActive()) {
        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        return line;
    }
#endif

    std::string line;
    while (true) {
        const InputEvent event = ReadInputEvent();
        switch (event.kind) {
            case InputKind::Text:
                line += event.text;
                std::cout << event.text << std::flush;
                break;
            case InputKind::Backspace:
                if (EraseLastUtf8Character(line)) {
                    RedrawLine(prompt, line);
                }
                break;
            case InputKind::Tab: {
                CompletionResult completion = CompleteCommand(line, completion_callback_);
                if (completion.changed) {
                    line = std::move(completion.line);
                    RedrawLine(prompt, line);
                } else if (completion.matches.size() > 1) {
                    std::cout << '\n';
                    for (const auto& match : completion.matches) {
                        std::cout << "  " << match << '\n';
                    }
                    RedrawLine(prompt, line);
                }
                break;
            }
            case InputKind::Enter:
                std::cout << '\n';
                return line;
            case InputKind::Cancel:
                std::cout << "^C\n";
                return std::string{};
            case InputKind::EndOfInput:
                if (line.empty()) {
                    return std::nullopt;
                }
                std::cout << '\n';
                return line;
            case InputKind::Ignore:
                break;
        }
    }
}

}  // namespace devops::tui
