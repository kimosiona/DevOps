#include "tools/FileWriteTool.h"

#include <filesystem>
#include <fstream>

namespace devops::tools {

FileWriteResult FileWriteTool::Write(const std::string& path,
                                     const std::string& content) const
{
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

    result.success = true;
    return result;
}

FileWriteResult FileWriteTool::Append(const std::string& path,
                                      const std::string& content) const
{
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
