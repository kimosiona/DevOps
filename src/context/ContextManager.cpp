#include "context/ContextManager.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace fs = std::filesystem;

namespace devops::context {

namespace {

bool HasValidRolePrefix(const std::string& line) {
    return line.rfind("User: ", 0) == 0 || line.rfind("Agent: ", 0) == 0;
}

std::string EscapeLine(const std::string& text) {
    std::string escaped;
    for (char c : text) {
        switch (c) {
            case '\\':
                escaped += "\\\\";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped.push_back(c);
                break;
        }
    }
    return escaped;
}

std::string UnescapeLine(const std::string& text) {
    std::string unescaped;
    bool escaping = false;

    for (char c : text) {
        if (escaping) {
            switch (c) {
                case 'n':
                    unescaped.push_back('\n');
                    break;
                case 'r':
                    unescaped.push_back('\r');
                    break;
                case 't':
                    unescaped.push_back('\t');
                    break;
                case '\\':
                    unescaped.push_back('\\');
                    break;
                default:
                    unescaped.push_back(c);
                    break;
            }
            escaping = false;
        } else if (c == '\\') {
            escaping = true;
        } else {
            unescaped.push_back(c);
        }
    }

    if (escaping) {
        unescaped.push_back('\\');
    }
    return unescaped;
}

}  // namespace

ContextManager::ContextManager() : ContextManager("data/context.txt") {}

ContextManager::ContextManager(std::string context_path) : context_path_(std::move(context_path)) {
    Load();
}

void ContextManager::AddUserInput(const std::string& input) {
    AddMessage("User", input);
}

void ContextManager::AddAgentOutput(const std::string& output) {
    AddMessage("Agent", output);
}

std::vector<std::string> ContextManager::GetMessages() const {
    return messages_;
}

bool ContextManager::Clear() {
    messages_.clear();
    last_error_.clear();
    return Save();
}

bool ContextManager::Load() {
    messages_.clear();
    last_error_.clear();

    std::ifstream file(context_path_);
    if (!file.is_open()) {
        return true;
    }

    std::string line;
    int line_number = 0;
    while (std::getline(file, line)) {
        ++line_number;
        if (line.empty()) {
            continue;
        }

        const std::string message = UnescapeLine(line);
        if (!HasValidRolePrefix(message)) {
            messages_.clear();
            last_error_ = "Context load failed: invalid context line " +
                          std::to_string(line_number) + ".";
            return false;
        }
        messages_.push_back(message);
    }

    return true;
}

bool ContextManager::Save() const {
    try {
        EnsureDataDirectory();
        std::ofstream file(context_path_, std::ios::trunc);
        if (!file.is_open()) {
            return false;
        }

        for (const auto& message : messages_) {
            file << EscapeLine(message) << '\n';
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::string ContextManager::FormatMessages() const {
    if (!last_error_.empty()) {
        return last_error_;
    }

    if (messages_.empty()) {
        return "No context found.";
    }

    std::ostringstream output;
    output << "=== Context (" << messages_.size() << " messages) ===\n";
    for (const auto& message : messages_) {
        output << "  " << message << '\n';
    }
    return output.str();
}

std::string ContextManager::GetLastError() const {
    return last_error_;
}

std::string ContextManager::GetContextPath() const {
    return context_path_;
}

void ContextManager::EnsureDataDirectory() const {
    const fs::path dir = fs::path(context_path_).parent_path();
    if (!dir.empty() && !fs::exists(dir)) {
        fs::create_directories(dir);
    }
}

void ContextManager::AddMessage(const std::string& role, const std::string& text) {
    last_error_.clear();
    messages_.push_back(role + ": " + text);
    Save();
}

}  // namespace devops::context
