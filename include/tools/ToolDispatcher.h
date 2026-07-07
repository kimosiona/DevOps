#pragma once

#include <string>

#include "tools/ToolResult.h"

namespace devops::tools {
class ToolDispatcher {
   public:
    ToolResult Execute(const std::string& input) const;

   private:
    ToolResult ExecuteRead(const std::string& path) const;
    ToolResult ExecuteWrite(const std::string& path, const std::string& content) const;
};

}  // namespace devops::tools