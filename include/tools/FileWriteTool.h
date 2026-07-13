#pragma once

#include <string>

namespace devops::tools {
struct FileWriteResult {
    bool success = false;
    std::string error;
    std::string diff;  // unified diff（新文件为空→新增，已有文件→覆盖差异）
};

class FileWriteTool {
   public:
    FileWriteResult Write(const std::string& path, const std::string& content) const;

    FileWriteResult Append(const std::string& path, const std::string& content) const;
};

}  // namespace devops::tools
