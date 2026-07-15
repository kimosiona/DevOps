#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace devops::tui {

struct CompletionResult {
    std::string line;
    std::vector<std::string> matches;
    bool changed = false;
};

class LineEditor {
   public:
    using CompletionCallback = std::function<std::vector<std::string>(const std::string& prefix)>;

    explicit LineEditor(CompletionCallback completion_callback);

    std::optional<std::string> ReadLine(const std::string& prompt,
                                        const std::vector<std::string>& input_history = {}) const;

    static void InsertNewline(std::string& value);
    static bool EraseLastUtf8Character(std::string& value);
    static CompletionResult CompleteCommand(const std::string& line,
                                            const CompletionCallback& completion_callback);

   private:
    CompletionCallback completion_callback_;
};

}  // namespace devops::tui
