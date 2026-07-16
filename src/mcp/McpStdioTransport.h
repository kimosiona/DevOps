#pragma once

#include <string>
#include <system_error>
#include <vector>

#include "mcp/McpClient.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#endif

namespace devops::mcp {
struct McpClient::SessionState {
    bool launched = false;
    bool initialized = false;
    bool tools_loaded = false;
    int next_request_id = 1;

    std::string negotiated_protocol_version;
    std::string http_session_id;
    std::string pending_stdout;
    std::string pending_stderr;
    std::string runtime_error;
    std::vector<McpTool> cached_tools;

#ifdef _WIN32
    HANDLE process_handle = nullptr;
    HANDLE thread_handle = nullptr;
    HANDLE stdin_write = nullptr;
    HANDLE stdout_read = nullptr;
    HANDLE stderr_read = nullptr;
#else
    pid_t process_id = -1;
    int stdin_write = -1;
    int stdout_read = -1;
    int stderr_read = -1;
#endif
};

namespace internal {
void CloseSessionHandles(McpClient::SessionState& session);

bool LaunchStdioServer(const McpServerConfig& server, McpClient::SessionState& session,
                       std::string& error);

bool WriteToServer(McpClient::SessionState& session, const std::string& message,
                   std::string& error);

bool ReadLineFromServer(McpClient::SessionState& session, std::string& line, std::string& error);
}  // namespace internal
}  // namespace devops::mcp
