#pragma once

#include <string>

namespace devops::tools 
{
    struct FileReadResult 
    {
        bool success = false;
        std::string content;
        std::string error;
    };

    class FileReadTool {
    public:
        FileReadResult Read(const std::string& path) const;
    };

}  // namespace devops::tools
