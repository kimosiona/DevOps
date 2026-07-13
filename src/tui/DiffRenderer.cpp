#include "tui/DiffRenderer.h"

#include <sstream>

#include "tui/Colors.h"

namespace devops::tui {

std::string DiffRenderer::Render(const std::string& raw_diff,
                                 std::size_t terminal_width) const {
    std::istringstream stream(raw_diff);
    std::string line;
    std::ostringstream output;

    bool in_hunk = false;
    int added_lines = 0;
    int removed_lines = 0;
    std::string current_file;

    while (std::getline(stream, line)) {
        // --- a/path  /  +++ b/path
        if (line.rfind("--- a/", 0) == 0 || line.rfind("+++ b/", 0) == 0) {
            char prefix = line[0];
            current_file = ExtractFilePath(line);
            added_lines = 0;
            removed_lines = 0;
            in_hunk = false;

            std::string label = (prefix == '-') ? "--- a/" : "+++ b/";
            std::string color = (prefix == '-') ? Color::BrightRed : Color::BrightGreen;
            output << "\n" << Color::Bold << Color::Cyan
                   << label << current_file << Color::Reset << "\n";
            continue;
        }

        // diff --git a/path b/path
        if (line.rfind("diff --git", 0) == 0) {
            if (!current_file.empty()) {
                output << RenderFileSummary(current_file, added_lines, removed_lines);
            }
            current_file = ExtractFilePath(line);
            added_lines = 0;
            removed_lines = 0;
            in_hunk = false;
            output << Color::Bold << Color::Cyan
                   << current_file << Color::Reset << "\n";
            continue;
        }

        // @@ hunk header
        if (line.rfind("@@", 0) == 0) {
            in_hunk = true;
            output << RenderHunkHeader(line) << "\n";
            continue;
        }

        // diff content inside hunk
        if (in_hunk) {
            char first_char = line.empty() ? ' ' : line[0];
            std::string content =
                line.size() > 1 ? line.substr(1) : "";

            content = TruncateLine(content, terminal_width);

            switch (first_char) {
                case '+':
                    added_lines++;
                    output << Color::BrightGreen << "+ " << content
                           << Color::Reset << "\n";
                    break;
                case '-':
                    removed_lines++;
                    output << Color::BrightRed << "- " << content
                           << Color::Reset << "\n";
                    break;
                case ' ':
                    output << Color::Gray << "  " << content
                           << Color::Reset << "\n";
                    break;
                default:
                    output << line << "\n";
                    break;
            }
        }
    }

    // 最后一个文件的摘要
    if (!current_file.empty()) {
        output << RenderFileSummary(current_file, added_lines, removed_lines);
    }

    return output.str();
}

std::string DiffRenderer::RenderChange(const std::string& file_path,
                                       const std::string& old_text,
                                       const std::string& new_text,
                                       std::size_t terminal_width) const {
    // 统计行数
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

    // 构造 unified diff
    std::ostringstream diff;
    diff << "--- a/" << file_path << "\n";
    diff << "+++ b/" << file_path << "\n";
    diff << "@@ -1," << old_lines << " +1," << new_lines << " @@\n";

    // 旧内容标 -
    std::istringstream old_stream(old_text);
    std::string old_line;
    while (std::getline(old_stream, old_line)) {
        diff << "-" << old_line << "\n";
    }
    // 处理 old_text 末尾没有换行的情况
    if (!old_text.empty() && old_text.back() != '\n') {
        // 最后一行已由 getline 处理
    }

    // 新内容标 +
    std::istringstream new_stream(new_text);
    std::string new_line;
    while (std::getline(new_stream, new_line)) {
        diff << "+" << new_line << "\n";
    }

    // 着色渲染
    return Render(diff.str(), terminal_width);
}

std::string DiffRenderer::ExtractFilePath(const std::string& diff_line) const {
    // "diff --git a/path b/path" → "path"
    size_t pos = diff_line.find(" b/");
    if (pos != std::string::npos) {
        return diff_line.substr(pos + 3);
    }
    // "--- a/path" or "+++ b/path"
    pos = diff_line.find(" a/");
    if (pos != std::string::npos) {
        return diff_line.substr(pos + 3);
    }
    pos = diff_line.find(" b/");
    if (pos != std::string::npos) {
        return diff_line.substr(pos + 3);
    }
    return diff_line;
}

std::string DiffRenderer::RenderHunkHeader(const std::string& header) const {
    return Color::Bold + Color::Magenta + header + Color::Reset;
}

std::string DiffRenderer::RenderFileSummary(const std::string& file, int added,
                                             int removed) const {
    std::ostringstream summary;
    summary << Color::Bold << Color::Yellow << " " << file << " " << Color::Reset;

    if (added > 0) {
        summary << Color::BrightGreen << "+" << added << Color::Reset << " ";
    }
    if (removed > 0) {
        summary << Color::BrightRed << "-" << removed << Color::Reset;
    }
    summary << "\n";
    return summary.str();
}

std::string DiffRenderer::TruncateLine(const std::string& line,
                                       std::size_t max_width) const {
    if (max_width < 8) return line;
    if (line.length() <= max_width - 2) return line;
    return line.substr(0, max_width - 5) + "...";
}

}  // namespace devops::tui
