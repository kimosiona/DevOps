#pragma once

#include <string>

namespace devops::tools
{
    struct FileWriteResult
    {
        bool success = false;
        std::string error;
    };

    class FileWriteTool {
    public:
        FileWriteResult Write(const std::string& path,
                              const std::string& content) const;

        FileWriteResult Append(const std::string& path,
                               const std::string& content) const;
    };

}  // namespace devops::tools
