#pragma once

#include <string>
#include <vector>

namespace devops::mcp {

struct McpTool {
    std::string name;
    std::string description;
    std::string usage;
};

struct McpCallResult {
    bool success = false;
    std::string output;
    std::string error;
};

class McpClient {
   public:
    std::vector<McpTool> ListTools() const {
        return {
            {"echo", "Return the provided text for MCP connectivity checks.",
             "mcp call echo <text>"},
            {"project_info", "Show basic information about this AI Coding Agent project.",
             "mcp call project_info"},
        };
    }

    McpCallResult CallTool(const std::string& name, const std::string& arguments) const {
        McpCallResult result;

        if (name == "echo") {
            result.success = true;
            result.output = "MCP echo: " + arguments;
            return result;
        }

        if (name == "project_info") {
            result.success = true;
            result.output =
                "Project: AI Coding Agent\n"
                "Language: C++17\n"
                "Interface: terminal TUI\n"
                "Build system: CMake\n"
                "MCP tools: echo, project_info";
            return result;
        }

        result.error = "Unknown MCP tool: " + name;
        return result;
    }
};

}  // namespace devops::mcp
