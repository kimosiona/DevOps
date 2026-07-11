#pragma once

#include <string>
#include <vector>

#include "McpJson.h"
#include "McpStdioTransport.h"
#include "mcp/McpClient.h"

namespace devops::mcp::internal {
inline constexpr char kJsonRpcVersion[] = "2.0";

std::string FormatToolContent(const JsonValue& result);

std::string FormatMcpProtocolError(const JsonValue& error_object);

bool SendRequestAndWait(McpClient::SessionState& session, JsonValue request, JsonValue& response,
                        std::string& error);

bool EnsureSessionReady(const McpServerConfig& server, McpClient::SessionState& session,
                        std::string& error);

std::vector<McpTool> ParseToolsFromResponse(const JsonValue& response, std::string& error);
}  // namespace devops::mcp::internal
