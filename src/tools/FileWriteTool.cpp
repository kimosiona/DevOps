#include "tools/FileWriteTool.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace devops::tools {

FileWriteResult FileWriteTool::Write(const std::string& path, const std::string& content) const {
    FileWriteResult result;

    if (path.empty()) {
        result.error = "File path is empty.";
        return result;
    }

    const std::filesystem::path file_path(path);

    if (!file_path.parent_path().empty()) {
        std::error_code ec;
        std::filesystem::create_directories(file_path.parent_path(), ec);
        if (ec) {
            result.error = "Failed to create parent directory: " + ec.message();
            return result;
        }
    }

    // 读取旧内容（用于生成 diff）
    std::string old_content;
    bool file_existed = std::filesystem::is_regular_file(file_path);

    if (file_existed) {
        std::ifstream input(file_path, std::ios::binary);
        if (input) {
            old_content.assign((std::istreambuf_iterator<char>(input)),
                               std::istreambuf_iterator<char>());
            input.close();
        }
    }

    std::ofstream file(file_path, std::ios::trunc);
    if (!file.is_open()) {
        result.error = "Failed to open file for writing: " + path;
        return result;
    }

    file << content;

    if (file.fail()) {
        result.error = "Failed to write to file: " + path;
        return result;
    }

    // 生成 unified diff
    {
        auto count_lines = [file_existed](const std::string& text) -> int {
            if (text.empty()) return file_existed ? 1 : 0;
            int count = 1;
            for (char c : text) {
                if (c == '\n') count++;
            }
            return count;
        };

        int old_lines = count_lines(old_content);
        int new_lines = count_lines(content);

        std::ostringstream diff;
        diff << "--- a/" << path << "\n";
        diff << "+++ b/" << path << "\n";
        diff << "@@ -1," << old_lines << " +1," << new_lines << " @@\n";

        std::istringstream old_stream(old_content);
        std::string old_line;
        while (std::getline(old_stream, old_line)) {
            diff << "-" << old_line << "\n";
        }

        std::istringstream new_stream(content);
        std::string new_line;
        while (std::getline(new_stream, new_line)) {
            diff << "+" << new_line << "\n";
        }

        result.diff = diff.str();
    }

    result.success = true;
    return result;
}

FileWriteResult FileWriteTool::Append(const std::string& path, const std::string& content) const {
    FileWriteResult result;

    if (path.empty()) {
        result.error = "File path is empty.";
        return result;
    }

    const std::filesystem::path file_path(path);

    if (!file_path.parent_path().empty()) {
        std::error_code ec;
        std::filesystem::create_directories(file_path.parent_path(), ec);
        if (ec) {
            result.error = "Failed to create parent directory: " + ec.message();
            return result;
        }
    }

    std::ofstream file(file_path, std::ios::app);
    if (!file.is_open()) {
        result.error = "Failed to open file for appending: " + path;
        return result;
    }

    file << content;

    if (file.fail()) {
        result.error = "Failed to append to file: " + path;
        return result;
    }

    result.success = true;
    return result;
}

}  // namespace devops::tools
