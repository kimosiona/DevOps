#include "tui/LineEditor.h"

#include <csignal>
#include <cstdio>
#include <iostream>
#include <utility>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {

enum class InputKind {
    Text,
    Submit,
    Newline,
    Backspace,
    Tab,
    HistoryPrevious,
    HistoryNext,
    Cancel,
    EndOfInput,
    Ignore
};

struct InputEvent {
    InputKind kind = InputKind::Ignore;
    std::string text;
};

constexpr const char* kContinuationPrompt = "...> ";

void RedrawLine(const std::string& prompt, const std::string& line) {
    std::cout << "\r\033[2K" << prompt << line << std::flush;
}

void RedrawCurrentLine(const std::string& prompt, const std::string& input) {
    const std::size_t line_break = input.find_last_of('\n');
    if (line_break == std::string::npos) {
        RedrawLine(prompt, input);
        return;
    }
    RedrawLine(kContinuationPrompt, input.substr(line_break + 1));
}

#ifdef _WIN32

bool IsInteractiveInput() {
    return _isatty(_fileno(stdin)) != 0;
}

bool CanReadConsoleEvents() {
    const HANDLE input_handle = GetStdHandle(STD_INPUT_HANDLE);
    DWORD console_mode = 0;
    return input_handle != INVALID_HANDLE_VALUE && input_handle != nullptr &&
           GetConsoleMode(input_handle, &console_mode) != 0;
}

bool HasRecordedControl(const KEY_EVENT_RECORD& key_event) {
    return (key_event.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
}

bool IsControlPressed(const KEY_EVENT_RECORD& key_event) {
    const bool recorded_control = HasRecordedControl(key_event);
    const bool physical_control = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    return recorded_control || physical_control;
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
    static wchar_t pending_high_surrogate = L'\0';
    const HANDLE input_handle = GetStdHandle(STD_INPUT_HANDLE);

    while (true) {
        INPUT_RECORD input_record{};
        DWORD records_read = 0;
        if (ReadConsoleInputW(input_handle, &input_record, 1, &records_read) == 0 ||
            records_read == 0) {
            return {InputKind::EndOfInput, {}};
        }
        if (input_record.EventType != KEY_EVENT || !input_record.Event.KeyEvent.bKeyDown) {
            continue;
        }

        const KEY_EVENT_RECORD& key_event = input_record.Event.KeyEvent;
        const bool control_pressed = IsControlPressed(key_event);
        const wchar_t character = key_event.uChar.UnicodeChar;

        if (HasRecordedControl(key_event) && key_event.wVirtualKeyCode == 'C') {
            std::raise(SIGINT);
            return {InputKind::Ignore, {}};
        }
        if (key_event.wVirtualKeyCode == VK_RETURN) {
            return {control_pressed || character == L'\n' ? InputKind::Newline
                                                           : InputKind::Submit,
                    {}};
        }
        if ((HasRecordedControl(key_event) && key_event.wVirtualKeyCode == 'J') ||
            character == L'\n') {
            return {InputKind::Newline, {}};
        }
        if (key_event.wVirtualKeyCode == VK_ESCAPE) {
            return {InputKind::Cancel, {}};
        }
        if (key_event.wVirtualKeyCode == VK_BACK) {
            return {InputKind::Backspace, {}};
        }
        if (key_event.wVirtualKeyCode == VK_TAB) {
            return {InputKind::Tab, {}};
        }
        if (key_event.wVirtualKeyCode == VK_UP) {
            return {InputKind::HistoryPrevious, {}};
        }
        if (key_event.wVirtualKeyCode == VK_DOWN) {
            return {InputKind::HistoryNext, {}};
        }

        if (character == 4 || character == 26) {
            return {InputKind::EndOfInput, {}};
        }
        if (character < 0x20) {
            return {InputKind::Ignore, {}};
        }

        if (character >= 0xD800 && character <= 0xDBFF) {
            pending_high_surrogate = character;
            return {InputKind::Ignore, {}};
        }
        if (character >= 0xDC00 && character <= 0xDFFF) {
            if (pending_high_surrogate == L'\0') {
                return {InputKind::Ignore, {}};
            }
            const wchar_t wide_characters[2] = {pending_high_surrogate, character};
            pending_high_surrogate = L'\0';
            return {InputKind::Text, WideToUtf8(wide_characters, 2)};
        }

        pending_high_surrogate = L'\0';
        return {InputKind::Text, WideToUtf8(&character, 1)};
    }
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

InputKind ConsumeEscapeSequence() {
    fd_set descriptors;
    FD_ZERO(&descriptors);
    FD_SET(STDIN_FILENO, &descriptors);
    timeval timeout{0, 10000};
    if (select(STDIN_FILENO + 1, &descriptors, nullptr, nullptr, &timeout) <= 0) {
        return InputKind::Cancel;
    }

    unsigned char character = 0;
    if (read(STDIN_FILENO, &character, 1) != 1) {
        return InputKind::Cancel;
    }
    if (character != '[' && character != 'O') {
        return InputKind::Ignore;
    }

    for (int index = 0; index < 7; ++index) {
        fd_set descriptors;
        FD_ZERO(&descriptors);
        FD_SET(STDIN_FILENO, &descriptors);
        timeval timeout{0, 10000};
        if (select(STDIN_FILENO + 1, &descriptors, nullptr, nullptr, &timeout) <= 0) {
            return InputKind::Ignore;
        }

        character = 0;
        if (read(STDIN_FILENO, &character, 1) != 1) {
            return InputKind::Ignore;
        }
        if (character == 'A') {
            return InputKind::HistoryPrevious;
        }
        if (character == 'B') {
            return InputKind::HistoryNext;
        }
        if (character >= 0x40 && character <= 0x7E) {
            return InputKind::Ignore;
        }
    }
    return InputKind::Ignore;
}

InputEvent ReadInputEvent() {
    unsigned char character = 0;
    if (read(STDIN_FILENO, &character, 1) != 1) {
        return {InputKind::EndOfInput, {}};
    }
    if (character == '\r') {
        return {InputKind::Submit, {}};
    }
    if (character == '\n') {
        return {InputKind::Newline, {}};
    }
    if (character == '\b' || character == 0x7F) {
        return {InputKind::Backspace, {}};
    }
    if (character == '\t') {
        return {InputKind::Tab, {}};
    }
    if (character == 3) {
        std::raise(SIGINT);
        return {InputKind::Ignore, {}};
    }
    if (character == 4) {
        return {InputKind::EndOfInput, {}};
    }
    if (character == 0x1B) {
        return {ConsumeEscapeSequence(), {}};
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

void LineEditor::InsertNewline(std::string& value) {
    value.push_back('\n');
}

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
    if (line.empty() || line.find_first_of(" \t\n\r") != std::string::npos ||
        !completion_callback) {
        return result;
    }

    result.matches = completion_callback(line);
    if (result.matches.size() == 1 && result.matches.front() != line) {
        result.line = result.matches.front();
        result.changed = true;
    }
    return result;
}

std::optional<std::string> LineEditor::ReadLine(
    const std::string& prompt, const std::vector<std::string>& input_history) const {
    std::cout << prompt << std::flush;
    if (!IsInteractiveInput()) {
        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        return line;
    }

#ifdef _WIN32
    if (!CanReadConsoleEvents()) {
        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        return line;
    }
#else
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
    std::string history_draft;
    std::size_t history_index = input_history.size();
    while (true) {
        const InputEvent event = ReadInputEvent();
        switch (event.kind) {
            case InputKind::Text:
                line += event.text;
                history_index = input_history.size();
                std::cout << event.text << std::flush;
                break;
            case InputKind::Backspace: {
                const bool removes_line_break = !line.empty() && line.back() == '\n';
                if (EraseLastUtf8Character(line)) {
                    history_index = input_history.size();
                    if (removes_line_break) {
                        std::cout << "\r\033[2K\033[1A";
                    }
                    RedrawCurrentLine(prompt, line);
                }
                break;
            }
            case InputKind::Tab: {
                if (line.find('\n') != std::string::npos) {
                    break;
                }
                CompletionResult completion = CompleteCommand(line, completion_callback_);
                if (completion.changed) {
                    line = std::move(completion.line);
                    history_index = input_history.size();
                    RedrawCurrentLine(prompt, line);
                } else if (completion.matches.size() > 1) {
                    std::cout << '\n';
                    for (const auto& match : completion.matches) {
                        std::cout << "  " << match << '\n';
                    }
                    RedrawCurrentLine(prompt, line);
                }
                break;
            }
            case InputKind::Newline:
                InsertNewline(line);
                history_index = input_history.size();
                std::cout << '\n' << kContinuationPrompt << std::flush;
                break;
            case InputKind::HistoryPrevious:
                if (input_history.empty() || history_index == 0) {
                    break;
                }
                if (history_index == input_history.size()) {
                    history_draft = line;
                }
                line = input_history[--history_index];
                RedrawCurrentLine(prompt, line);
                break;
            case InputKind::HistoryNext:
                if (history_index == input_history.size()) {
                    break;
                }
                ++history_index;
                line = history_index == input_history.size() ? history_draft
                                                             : input_history[history_index];
                RedrawCurrentLine(prompt, line);
                break;
            case InputKind::Submit:
                std::cout << '\n';
                return line;
            case InputKind::Cancel:
                std::cout << '\n';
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
