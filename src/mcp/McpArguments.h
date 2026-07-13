#pragma once

#include <string>

#include "McpJson.h"

namespace devops::mcp {
struct McpTool;

namespace internal {
bool ParseToolArgumentsForTool(const std::string& arguments, const McpTool* tool, JsonValue& parsed,
                               std::string& error);

std::string BuildToolUsageFromSchema(const std::string& tool_name, const JsonValue* schema);

std::string BuildArgumentHelp(const std::string& tool_name, const std::string& usage);
}  // namespace internal
}  // namespace devops::mcp
