#pragma once

#include <cstddef>
#include <string>

namespace devops::tools {

struct FileEditResult {
    bool success = false;
    std::size_t replacements = 0;
    std::string error;
    std::string diff;  // unified diff 文本（供 DiffRenderer 着色展示）
};

class FileEditTool {
   public:
    FileEditResult Replace(const std::string& path, const std::string& old_text,
                           const std::string& new_text) const;
};

}  // namespace devops::tools
