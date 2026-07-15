#include "tools/FileEditTool.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

namespace devops::tools {

namespace {

std::string ToCrLf(const std::string& text) {
    std::string converted;
    converted.reserve(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == '\n' && (index == 0 || text[index - 1] != '\r')) {
            converted += '\r';
        }
        converted += text[index];
    }
    return converted;
}

}  // namespace

FileEditResult FileEditTool::Replace(const std::string& path, const std::string& old_text,
                                     const std::string& new_text) const {
    FileEditResult result;
    if (path.empty()) {
        result.error = "File path is empty";
        return result;
    }
    if (old_text.empty()) {
        result.error = "Text to replace is empty";
        return result;
    }

    std::error_code error_code;
    if (!std::filesystem::is_regular_file(path, error_code)) {
        result.error = "File does not exist or is not a regular file: " + path;
        return result;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        result.error = "Unable to open file for reading: " + path;
        return result;
    }

    std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();

    std::string text_to_replace = old_text;
    std::string replacement_text = new_text;
    std::size_t position = content.find(text_to_replace);
    if (position == std::string::npos && content.find("\r\n") != std::string::npos) {
        text_to_replace = ToCrLf(old_text);
        position = content.find(text_to_replace);
        replacement_text = ToCrLf(new_text);
    }
    if (position == std::string::npos) {
        result.error = "Text to replace was not found in: " + path;
        return result;
    }

    content.replace(position, text_to_replace.size(), replacement_text);

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        result.error = "Unable to open file for writing: " + path;
        return result;
    }
    output.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!output) {
        result.error = "Unable to write file: " + path;
        return result;
    }

    // 生成 unified diff
    {
        auto count_lines = [](const std::string& text) -> int {
            if (text.empty()) return 1;
            int count = 1;
            for (char c : text) {
                if (c == '\n') count++;
            }
            return count;
        };

        int old_lines = count_lines(old_text);
        int new_lines = count_lines(new_text);

        std::ostringstream diff;
        diff << "--- a/" << path << "\n";
        diff << "+++ b/" << path << "\n";
        diff << "@@ -1," << old_lines << " +1," << new_lines << " @@\n";

        std::istringstream old_stream(old_text);
        std::string old_line;
        while (std::getline(old_stream, old_line)) {
            diff << "-" << old_line << "\n";
        }

        std::istringstream new_stream(new_text);
        std::string new_line;
        while (std::getline(new_stream, new_line)) {
            diff << "+" << new_line << "\n";
        }

        result.diff = diff.str();
    }

    result.success = true;
    result.replacements = 1;
    return result;
}

}  // namespace devops::tools
