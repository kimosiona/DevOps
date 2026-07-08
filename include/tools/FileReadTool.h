#pragma once

#include <string>
//devops::tools相当于是名
namespace devops::tools {

//这里的FileReadResult相当于是姓
//全称是devops::tools::ShellResult

struct FileReadResult {
    bool success = false;
    std::string content;
    std::string error;
};


class FileReadTool {
   public:
   //读字符串
    FileReadResult Read(const std::string& path) const;
};

}  // namespace devops::tools
