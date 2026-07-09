#pragma once

#include <cstddef>
#include <string>

namespace devops::tools {

struct FileEditResult {
    bool success = false;
    std::size_t replacements = 0;
    std::string error;
};

class FileEditTool {
   public:
    FileEditResult Replace(const std::string& path, const std::string& old_text,
                           const std::string& new_text) const;
};

}  // namespace devops::tools
