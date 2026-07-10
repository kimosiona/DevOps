#pragma once

#include <string>
#include <vector>

namespace devops::mcp {

struct McpServerConfig {
    std::string name;
    std::string description;
    std::string transport;
    std::string endpoint;
    std::string command;
    bool enabled = true;
};

struct McpServerState {
    std::string name;
    std::string transport;
    std::string location;
    std::string status;
    std::string message;
    bool enabled = true;
};

struct McpTool {
    std::string name;
    std::string description;
    std::string usage;
    std::string server_name;
    std::string input_schema;
};

struct McpCallResult {
    bool success = false;
    std::string output;
    std::string error;
};

class McpClient {
   public:
    McpClient();

    std::vector<McpTool> ListTools() const;
    std::vector<McpServerState> ListServerStates() const;
    McpCallResult CallTool(const std::string& name, const std::string& arguments) const;

    const std::vector<McpServerConfig>& ListServers() const;
    const std::string& LastError() const;

   private:
    struct ToolResolution {
        bool success = false;
        const McpServerConfig* server = nullptr;
        std::string tool_name;
        std::string error;
    };

    bool LoadConfig();
    bool LoadFromFile(const std::string& path);
    void LoadDefaultDemoServer();

    static bool IsDemoServer(const McpServerConfig& server);
    static bool SupportsToolDiscovery(const McpServerConfig& server);
    static std::string BuildServerLocation(const McpServerConfig& server);
    static std::string BuildServerStatus(const McpServerConfig& server);
    static std::string BuildServerMessage(const McpServerConfig& server);

    std::vector<McpTool> BuildDemoTools(const McpServerConfig& server) const;
    const McpServerConfig* FindServer(const std::string& server_name) const;
    std::vector<const McpServerConfig*> FindCandidateServersForTool(
        const std::string& tool_name) const;
    ToolResolution ResolveTool(const std::string& requested_name) const;
    McpCallResult CallDemoTool(const McpServerConfig& server, const std::string& tool_name,
                               const std::string& arguments) const;

    std::vector<McpServerConfig> servers_;
    std::string last_error_;
};

}  // namespace devops::mcp
