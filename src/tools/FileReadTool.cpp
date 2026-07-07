#include "tools/FileReadTool.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace devops::tools {

FileReadResult FileReadTool::Read(const std::string& path) const
{
    FileReadResult result;

    if (path.empty()) {
        result.error = "File path is empty.";
        return result;
    }

    const std::filesystem::path file_path(path);

    if (!std::filesystem::exists(file_path)) {
        result.error = "File does not exist: " + path;
        return result;
    }

    if (!std::filesystem::is_regular_file(file_path)) {
        result.error = "Path is not a regular file: " + path;
        return result;
    }

    std::ifstream file(file_path);
    if (!file.is_open()) {
        result.error = "Failed to open file: " + path;
        return result;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();

    result.success = true;
    result.content = buffer.str();
    return result;
}

}  // namespace devops::tools
