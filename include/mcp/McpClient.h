#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace devops::tools {
class HttpClient;
}

namespace devops::mcp {

namespace internal {
struct JsonValue;
}

struct McpServerConfig {
    std::string name;
    std::string description;
    std::string transport;
    std::string endpoint;
    std::string command;
    std::vector<std::string> headers;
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
    struct SessionState;

    McpClient();
    explicit McpClient(const std::string& config_path);
    McpClient(const std::string& config_path, std::shared_ptr<const tools::HttpClient> http_client);
    ~McpClient();

    McpClient(const McpClient&) = delete;
    McpClient& operator=(const McpClient&) = delete;

    std::vector<McpTool> ListTools() const;
    std::vector<McpTool> ListKnownTools() const;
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
    void CloseSessions() const;

    static bool IsDemoServer(const McpServerConfig& server);
    static bool SupportsToolDiscovery(const McpServerConfig& server);
    static bool IsHttpServer(const McpServerConfig& server);
    static std::string BuildServerLocation(const McpServerConfig& server);
    std::string BuildServerStatus(const McpServerConfig& server) const;
    std::string BuildServerMessage(const McpServerConfig& server) const;

    std::vector<McpTool> BuildDemoTools(const McpServerConfig& server) const;
    std::vector<McpTool> LoadToolsForServer(const McpServerConfig& server,
                                            std::string& error) const;
    bool SendHttpRequest(const McpServerConfig& server, SessionState& session,
                         internal::JsonValue request, internal::JsonValue& response,
                         std::string& error) const;
    bool SendHttpNotification(const McpServerConfig& server, SessionState& session,
                              internal::JsonValue notification, std::string& error) const;
    bool EnsureHttpSessionReady(const McpServerConfig& server, SessionState& session,
                                std::string& error) const;
    const McpServerConfig* FindServer(const std::string& server_name) const;
    std::vector<const McpServerConfig*> FindCandidateServersForTool(
        const std::string& tool_name) const;
    ToolResolution ResolveTool(const std::string& requested_name) const;
    McpCallResult CallDemoTool(const McpServerConfig& server, const std::string& tool_name,
                               const std::string& arguments) const;
    McpCallResult CallStdioTool(const McpServerConfig& server, const std::string& tool_name,
                                const std::string& arguments) const;
    McpCallResult CallHttpTool(const McpServerConfig& server, const std::string& tool_name,
                               const std::string& arguments) const;

    mutable std::unordered_map<std::string, std::unique_ptr<SessionState>> sessions_;
    std::shared_ptr<const tools::HttpClient> http_client_;
    std::vector<McpServerConfig> servers_;
    mutable std::string last_error_;
};

}  // namespace devops::mcp
