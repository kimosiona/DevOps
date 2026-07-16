#include "agent/Agent.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "agent/Task.h"
#include "llm/DeepSeekClient.h"
#include "permission/RiskLevel.h"
#include "storage/HistoryStorage.h"
#include "tools/HttpClient.h"
namespace {

constexpr std::size_t kMaxLlmToolResultChars = 8000;
constexpr std::size_t kMaxEmptyWebSearchAttempts = 2;
constexpr std::size_t kMaxClosedWebSearchCalls = 2;

const char kCodingAgentSystemPrompt[] =
    "You are a terminal AI assistant that can handle both coding tasks and general questions. "
    "Use local tools only when you need project information or must perform a local action. Use "
    "web_search for current facts such as weather. Never invent tool results. After one web "
    "search returns usable results, synthesize the answer immediately instead of rewriting the "
    "query. If two searches return no usable results, explain that current information could not "
    "be retrieved instead of searching again. Continue until you can give a concise final answer. "
    "Respond in the user's language.";

const char kSuccessfulWebSearchInstruction[] =
    "\n\n[Search control] This search returned usable results. Answer the user's question now "
    "using these results. Do not call web_search again for this task.";

const char kRetryWebSearchInstruction[] =
    "\n\n[Search control] No usable result was returned. You may make one more web_search with "
    "a shorter, broader query, or explain the limitation if another search is unlikely to help.";

const char kExhaustedWebSearchInstruction[] =
    "\n\n[Search control] Two searches returned no usable results. Do not call web_search again. "
    "Explain that current information could not be retrieved and suggest checking the configured "
    "online search provider.";

const char kClosedWebSearchInstruction[] =
    "Web search is already complete or unavailable for this task. Use the existing tool results "
    "to answer now. Do not call web_search again.";

const char kMutationToolConstraint[] =
    "The user's request may change local state. Before claiming that any file, command, or "
    "project state was changed, you must call a relevant local tool and wait for its successful "
    "result. For file-content changes, inspect with read_file and then use write_file or edit_file "
    "when a change is needed. Conversation context and web-search results are not evidence of "
    "the current local state. If a tool fails or is rejected, report that failure instead of "
    "claiming completion.";

const char kMutationToolRetry[] =
    "The user requested a local change, but no relevant local tool was successfully executed. Do "
    "not rely on conversation context, web-search results, or claim the current file state. Call "
    "an appropriate local tool and wait for its successful result before giving a final answer.";

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

int ParseTaskNumber(const std::string& task_id) {
    const std::string prefix = "task-";
    if (task_id.rfind(prefix, 0) != 0) {
        return 0;
    }

    try {
        return std::stoi(task_id.substr(prefix.size()));
    } catch (...) {
        return 0;
    }
}

bool IsContextCommand(const std::string& input) {
    const std::string trimmed = Trim(input);
    return trimmed == "context" || trimmed == "context clear";
}

bool TryParseRerunCommand(const std::string& input, std::string& task_id) {
    const std::string trimmed = Trim(input);
    const std::string prefix = "rerun ";

    if (trimmed.rfind(prefix, 0) != 0) {
        return false;
    }

    task_id = Trim(trimmed.substr(prefix.size()));
    return !task_id.empty();
}

bool TryLoadContextRerunCommand(const std::string& input, devops::storage::Storage& storage,
                                devops::agent::Task& source_task) {
    std::string task_id;
    if (!TryParseRerunCommand(input, task_id)) {
        return false;
    }

    if (!storage.LoadTask(task_id, source_task)) {
        return false;
    }

    return IsContextCommand(source_task.input);
}

std::string BuildRerunOutput(const devops::agent::Task& source_task, const std::string& output) {
    return "=== Re-run " + source_task.id + " ===\nOriginal input: " + source_task.input + "\n\n" +
           output;
}

std::string ToLowerAscii(std::string text) {
    for (char& character : text) {
        const unsigned char value = static_cast<unsigned char>(character);
        if (value < 128) {
            character = static_cast<char>(std::tolower(value));
        }
    }
    return text;
}

bool StartsWithAny(const std::string& text, const std::vector<std::string>& prefixes) {
    for (const auto& prefix : prefixes) {
        if (text.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    return false;
}

bool ContainsAny(const std::string& text, const std::vector<std::string>& values) {
    for (const auto& value : values) {
        if (text.find(value) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool HasMutationIntent(const std::string& input) {
    const std::string trimmed = Trim(input);
    static const std::vector<std::string> chinese_verbs = {
        "创建", "新建", "写入",   "覆盖",   "覆写", "修改", "编辑",
        "改成", "改为", "替换成", "替换为", "删除", "移除", "重命名",
    };
    static const std::vector<std::string> english_verbs = {
        "create ", "write ",  "overwrite ", "modify ",  "edit ",
        "delete ", "remove ", "rename ",    "replace ",
    };

    if (StartsWithAny(trimmed, chinese_verbs)) {
        return true;
    }
    if ((trimmed.rfind("请", 0) == 0 || trimmed.rfind("帮我", 0) == 0 ||
         trimmed.rfind("把", 0) == 0 || trimmed.rfind("将", 0) == 0) &&
        ContainsAny(trimmed, chinese_verbs)) {
        return true;
    }

    std::string english = ToLowerAscii(trimmed);
    if (english.rfind("please ", 0) == 0) {
        english = english.substr(7);
    }
    return StartsWithAny(english, english_verbs);
}

bool HasFileContentMutationIntent(const std::string& input) {
    const std::string trimmed = Trim(input);
    static const std::vector<std::string> chinese_verbs = {
        "创建", "新建", "写入", "覆盖", "覆写", "修改", "编辑", "改成", "改为", "替换成", "替换为",
    };
    static const std::vector<std::string> english_verbs = {
        "create ", "write ", "overwrite ", "modify ", "edit ", "replace ",
    };

    if (StartsWithAny(trimmed, chinese_verbs)) {
        return true;
    }
    if ((trimmed.rfind("请", 0) == 0 || trimmed.rfind("帮我", 0) == 0 ||
         trimmed.rfind("把", 0) == 0 || trimmed.rfind("将", 0) == 0) &&
        ContainsAny(trimmed, chinese_verbs)) {
        return true;
    }

    std::string english = ToLowerAscii(trimmed);
    if (english.rfind("please ", 0) == 0) {
        english = english.substr(7);
    }
    return StartsWithAny(english, english_verbs);
}

bool IsRelevantLocalMutationTool(const devops::llm::LlmToolCall& call) {
    return call.name == "read_file" || call.name == "write_file" || call.name == "edit_file" ||
           call.name == "shell_command" || call.name == "list_files";
}

bool IsFileContentMutationTool(const devops::llm::LlmToolCall& call) {
    return call.name == "write_file" || call.name == "edit_file";
}

bool IndicatesNoFileContentChange(const std::string& response) {
    const std::string normalized = ToLowerAscii(response);
    static const std::vector<std::string> no_change_phrases = {
        "no change", "no changes", "no update", "already has", "already contains",
        "无需修改",  "不用修改",   "无需更改",  "没有改动",    "已经是",
    };
    return ContainsAny(normalized, no_change_phrases);
}

bool IsDirectCommand(const std::string& input) {
    const std::string trimmed = Trim(input);
    if (trimmed == "history" || trimmed == "history clear" || trimmed == "diff" ||
        trimmed == "pwd" || trimmed == "list" || trimmed == "ls" || trimmed == "skills" ||
        trimmed == "mcp tools" || trimmed == "mcp servers" || trimmed == "mcp_tools" ||
        trimmed == "mcp_servers" || trimmed == "web search" || trimmed == "ci diagnose" ||
        trimmed == "ci rescue") {
        return true;
    }

    static const std::vector<std::string> prefixes = {
        "read ",       "write ", "edit ",        "shell ",     "run ",    "history ",
        "diff ",       "list ",  "ls ",          "skill ",     "replay ", "rerun ",
        "web search ", "mcp ",   "ci diagnose ", "ci rescue ",
    };
    for (const auto& prefix : prefixes) {
        if (trimmed.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    return false;
}

std::string SanitizeLlmToolName(const std::string& value) {
    std::string sanitized;
    sanitized.reserve(value.size());
    for (const unsigned char character : value) {
        sanitized.push_back(std::isalnum(character) ? static_cast<char>(character) : '_');
    }
    return sanitized;
}

bool IsLlmObjectSchema(const std::string& schema_text) {
    if (schema_text.empty()) {
        return true;
    }

    try {
        const nlohmann::json schema = nlohmann::json::parse(schema_text);
        if (!schema.is_object()) {
            return false;
        }
        const auto type = schema.find("type");
        return type == schema.end() || (type->is_string() && type->get<std::string>() == "object");
    } catch (const nlohmann::json::exception&) {
        return false;
    }
}

std::string McpToolNameWithoutServer(const devops::mcp::McpTool& tool) {
    const std::string server_prefix = tool.server_name + ".";
    if (tool.name.rfind(server_prefix, 0) == 0) {
        return tool.name.substr(server_prefix.size());
    }
    return tool.name;
}

std::vector<devops::llm::LlmToolDefinition> BuildLlmToolDefinitions(
    const std::vector<devops::mcp::McpTool>& mcp_tools,
    std::map<std::string, std::string>& mcp_tool_names) {
    using devops::llm::LlmToolDefinition;

    std::vector<LlmToolDefinition> definitions = {
        {"read_file", "Read a UTF-8 text file from the current project.",
         R"json({"type":"object","properties":{"path":{"type":"string","description":"Path to read"}},"required":["path"],"additionalProperties":false})json"},
        {"write_file", "Create or replace a text file. This may require user confirmation.",
         R"json({"type":"object","properties":{"path":{"type":"string"},"content":{"type":"string"}},"required":["path","content"],"additionalProperties":false})json"},
        {"edit_file", "Replace exact text in an existing file. This may require user confirmation.",
         R"json({"type":"object","properties":{"path":{"type":"string"},"old_text":{"type":"string"},"new_text":{"type":"string"}},"required":["path","old_text","new_text"],"additionalProperties":false})json"},
        {"shell_command",
         "Run a shell command in the current session directory. Dangerous commands require user "
         "confirmation.",
         R"json({"type":"object","properties":{"command":{"type":"string"}},"required":["command"],"additionalProperties":false})json"},
        {"list_files", "List files in a project directory.",
         R"json({"type":"object","properties":{"path":{"type":"string","description":"Optional directory path"}},"additionalProperties":false})json"},
        {"get_working_directory", "Show the current session working directory.",
         R"json({"type":"object","properties":{},"additionalProperties":false})json"},
        {"web_search", "Search the web for relevant documentation and sources.",
         R"json({"type":"object","properties":{"query":{"type":"string"}},"required":["query"],"additionalProperties":false})json"},
    };

    mcp_tool_names.clear();
    for (const auto& tool : mcp_tools) {
        if (tool.server_name.empty() || tool.name.empty()) {
            continue;
        }
        if (!IsLlmObjectSchema(tool.input_schema)) {
            continue;
        }

        const std::string tool_name = McpToolNameWithoutServer(tool);
        const std::string qualified_name = tool.server_name + "." + tool_name;
        std::string function_name =
            "mcp__" + SanitizeLlmToolName(tool.server_name) + "__" + SanitizeLlmToolName(tool_name);
        if (function_name.size() > 64) {
            function_name.resize(64);
        }
        const std::string base_name = function_name;
        for (std::size_t suffix = 2; mcp_tool_names.count(function_name) != 0; ++suffix) {
            const std::string suffix_text = "_" + std::to_string(suffix);
            function_name = base_name.substr(0, 64 - suffix_text.size()) + suffix_text;
        }

        mcp_tool_names.emplace(function_name, qualified_name);
        definitions.push_back(
            {function_name,
             "Call MCP tool " + qualified_name +
                 ". The user must approve this external tool call before it runs. " +
                 tool.description,
             tool.input_schema.empty() ? R"json({"type":"object"})json" : tool.input_schema});
    }
    return definitions;
}

devops::llm::LlmRequest BuildLlmRequest(
    const std::vector<devops::context::ContextMessage>& context_messages,
    const devops::agent::Task& task, const std::vector<devops::mcp::McpTool>& mcp_tools,
    std::map<std::string, std::string>& mcp_tool_names) {
    devops::llm::LlmRequest request;
    request.messages.push_back({devops::llm::LlmRole::System, kCodingAgentSystemPrompt, "", ""});
    if (HasMutationIntent(task.input)) {
        request.messages.push_back({devops::llm::LlmRole::System, kMutationToolConstraint, "", ""});
    }

    bool contains_current_task_input = false;
    for (const auto& context_message : context_messages) {
        const auto role = context_message.role == "user" ? devops::llm::LlmRole::User
                                                         : devops::llm::LlmRole::Assistant;
        request.messages.push_back({role, context_message.content, "", ""});
        contains_current_task_input =
            contains_current_task_input ||
            (context_message.task_id == task.id && context_message.role == "user");
    }

    if (!contains_current_task_input) {
        request.messages.push_back({devops::llm::LlmRole::User, task.input, "", ""});
    }

    request.tools = BuildLlmToolDefinitions(mcp_tools, mcp_tool_names);
    return request;
}

struct LlmToolCommand {
    bool success = false;
    std::string command;
    std::string target;
    std::string old_text;
    std::string new_text;
    std::string error;
};

bool ReadRequiredString(const nlohmann::json& arguments, const char* field, std::string& value,
                        std::string& error, bool allow_empty = false) {
    if (!arguments.contains(field) || !arguments[field].is_string()) {
        error = std::string("Tool argument '") + field + "' must be a string.";
        return false;
    }

    value = arguments[field].get<std::string>();
    if (!allow_empty && value.empty()) {
        error = std::string("Tool argument '") + field + "' must not be empty.";
        return false;
    }
    return true;
}

LlmToolCommand BuildLlmToolCommand(const devops::llm::LlmToolCall& call,
                                   const std::map<std::string, std::string>& mcp_tool_names) {
    LlmToolCommand result;
    nlohmann::json arguments;

    try {
        arguments = nlohmann::json::parse(call.arguments_json.empty() ? "{}" : call.arguments_json);
    } catch (const nlohmann::json::exception& exception) {
        result.error = std::string("Invalid JSON arguments: ") + exception.what();
        return result;
    }

    if (!arguments.is_object()) {
        result.error = "Tool arguments must be a JSON object.";
        return result;
    }

    const auto mcp_tool = mcp_tool_names.find(call.name);
    if (mcp_tool != mcp_tool_names.end()) {
        try {
            result.success = true;
            result.command = "mcp call " + mcp_tool->second + " " + arguments.dump();
            result.target = mcp_tool->second;
        } catch (const nlohmann::json::exception& exception) {
            result.error = std::string("Invalid MCP tool arguments: ") + exception.what();
        }
        return result;
    }

    std::string value;
    if (call.name == "read_file") {
        if (ReadRequiredString(arguments, "path", value, result.error)) {
            result.success = true;
            result.command = "read " + value;
            result.target = value;
        }
    } else if (call.name == "write_file") {
        std::string content;
        if (ReadRequiredString(arguments, "path", value, result.error) &&
            ReadRequiredString(arguments, "content", content, result.error, true)) {
            result.success = true;
            result.command = "write " + value + " " + content;
            result.target = value;
        }
    } else if (call.name == "edit_file") {
        std::string old_text;
        std::string new_text;
        if (ReadRequiredString(arguments, "path", value, result.error) &&
            ReadRequiredString(arguments, "old_text", old_text, result.error) &&
            ReadRequiredString(arguments, "new_text", new_text, result.error, true)) {
            result.success = true;
            result.command = "edit " + value + " " + old_text + " => " + new_text;
            result.target = value;
            result.old_text = std::move(old_text);
            result.new_text = std::move(new_text);
        }
    } else if (call.name == "shell_command") {
        if (ReadRequiredString(arguments, "command", value, result.error)) {
            result.success = true;
            result.command = "shell " + value;
            result.target = value;
        }
    } else if (call.name == "list_files") {
        if (arguments.contains("path")) {
            if (ReadRequiredString(arguments, "path", value, result.error)) {
                result.success = true;
                result.command = "list " + value;
                result.target = value;
            }
        } else {
            result.success = true;
            result.command = "list";
            result.target = ".";
        }
    } else if (call.name == "get_working_directory") {
        result.success = true;
        result.command = "pwd";
        result.target = ".";
    } else if (call.name == "web_search") {
        if (ReadRequiredString(arguments, "query", value, result.error)) {
            result.success = true;
            result.command = "web search " + value;
            result.target = value;
        }
    } else {
        result.error = "Unsupported AI tool: " + call.name;
    }

    return result;
}

bool RequiresExplicitAiApproval(const std::string& tool_name) {
    return tool_name == "write_file" || tool_name == "edit_file";
}

devops::tools::ToolResult BuildAiPermissionResult(const devops::llm::LlmToolCall& call,
                                                  const LlmToolCommand& command) {
    devops::tools::ToolResult result;
    result.need_permission = true;
    result.permission_request.action = "ai_" + call.name;
    result.permission_request.target = command.target;
    result.permission_request.risk_level = devops::permission::RiskLevel::High;
    result.permission_request.reason =
        "AI requested a local change. Review and approve this tool call before it runs.";
    result.error = "Waiting for user approval of AI tool: " + call.name;
    return result;
}

std::string FormatToolResult(const devops::tools::ToolResult& result) {
    if (result.success) {
        if (result.output.empty()) {
            return "Tool completed with no output.";
        }

        if (result.output.size() <= kMaxLlmToolResultChars) {
            return result.output;
        }

        const std::string marker = "\n\n[Tool output truncated before sending it to the AI model.]";
        return result.output.substr(0, kMaxLlmToolResultChars - marker.size()) + marker;
    }
    return "Tool failed: " + result.error;
}

bool HasUsableWebSearchResults(const devops::tools::ToolResult& result) {
    return result.success && result.output.find("Results: 0") == std::string::npos;
}

void RemoveLlmTool(devops::llm::LlmRequest& request, const std::string& tool_name) {
    request.tools.erase(std::remove_if(request.tools.begin(), request.tools.end(),
                                       [&tool_name](const devops::llm::LlmToolDefinition& tool) {
                                           return tool.name == tool_name;
                                       }),
                        request.tools.end());
}

std::string BuildWebSearchFallback(bool has_results, const std::string& latest_output) {
    if (has_results) {
        return "网页搜索已经取得结果，但模型没有完成摘要。以下是可用的原始搜索结果：\n\n" +
               latest_output;
    }
    return "当前没有检索到可用的实时信息。请确认 WEB_SEARCH_PROVIDER=bailian 且百炼 "
           "API Key 与网络连接可用，然后重试。";
}

}  // namespace

namespace devops::agent {

Agent::Agent() : Agent(nullptr) {}

Agent::Agent(std::shared_ptr<const llm::LlmClient> llm_client)
    : llm_client_(std::move(llm_client)) {
    if (llm_client_ == nullptr) {
        const auto config = llm::ReadDeepSeekConfigFromEnvironment();
        llm_client_ = std::make_shared<llm::DeepSeekClient>(
            config, std::make_shared<tools::CurlHttpClient>(config.timeout_seconds));
    }

    const auto tasks = storage_.LoadHistory();
    int max_task_id = 0;

    for (const auto& task : tasks) {
        const int number = ParseTaskNumber(task.id);
        if (number > max_task_id) {
            max_task_id = number;
        }
    }

    next_task_id_ = max_task_id + 1;
}

std::string ToString(TaskStatus status) {
    switch (status) {
        case TaskStatus::Waiting:
            return "waiting";
        case TaskStatus::Planning:
            return "planning";
        case TaskStatus::Running:
            return "running";
        case TaskStatus::Done:
            return "done";
        case TaskStatus::Failed:
            return "failed";
        case TaskStatus::NeedPermission:
            return "needPermission";
    }

    return "unknown";
}

Task Agent::CreateTask(const std::string& input) {
    Task task;
    task.id = "task-" + std::to_string(next_task_id_++);
    task.input = input;
    task.status = TaskStatus::Waiting;
    task.steps.push_back("Task created");

    Task context_rerun_source;
    const bool is_context_rerun = TryLoadContextRerunCommand(input, storage_, context_rerun_source);

    if (!IsContextCommand(input) && !is_context_rerun) {
        if (!context_.AddUserInput(input, task.id)) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
    }

    logger_.LogUserInput(task.id, input);
    logger_.LogStateChange(task.id, "none", ToString(task.status));
    return task;
}

tools::ToolResult Agent::ExecuteLlmTask(Task& task, bool permission_approved) {
    tools::ToolResult result;
    if (llm_client_ == nullptr) {
        result.error = "LLM client is not configured.";
        return result;
    }

    llm::LlmRequest request;
    std::vector<llm::LlmToolCall> tool_calls;
    std::map<std::string, std::string> mcp_tool_names;
    std::size_t next_tool_call_index = 0;
    std::size_t web_search_attempts = 0;
    std::size_t closed_web_search_calls = 0;
    bool web_search_closed = false;
    bool web_search_has_results = false;
    std::string latest_web_search_output;
    int mutation_tool_retries = 0;
    bool approve_pending_tool = false;
    bool has_successful_mutation_tool_execution = false;
    bool has_successful_file_content_mutation = false;
    bool has_successful_file_read = false;
    const bool requires_mutation_tool = HasMutationIntent(task.input);
    const bool requires_file_content_mutation = HasFileContentMutationIntent(task.input);

    const auto pending = pending_llm_executions_.find(task.id);
    if (pending != pending_llm_executions_.end()) {
        if (!permission_approved) {
            result.need_permission = true;
            result.permission_request = task.permission_request;
            result.error = task.error;
            return result;
        }

        request = pending->second.request;
        tool_calls = pending->second.tool_calls;
        mcp_tool_names = pending->second.mcp_tool_names;
        next_tool_call_index = pending->second.next_tool_call_index;
        web_search_attempts = pending->second.web_search_attempts;
        closed_web_search_calls = pending->second.closed_web_search_calls;
        web_search_closed = pending->second.web_search_closed;
        web_search_has_results = pending->second.web_search_has_results;
        latest_web_search_output = pending->second.latest_web_search_output;
        approve_pending_tool = true;
        pending_llm_executions_.erase(pending);
    } else {
        request = BuildLlmRequest(context_.GetMessages(), task, tool_dispatcher_.ListMcpTools(),
                                  mcp_tool_names);
    }

    while (true) {
        while (next_tool_call_index < tool_calls.size()) {
            const auto& call = tool_calls[next_tool_call_index];

            if (call.name == "web_search" && web_search_closed) {
                request.messages.push_back(
                    {llm::LlmRole::Tool, kClosedWebSearchInstruction, call.name, call.id});
                task.steps.push_back("AI tool skipped: web_search (search already closed)");
                ++closed_web_search_calls;
                ++next_tool_call_index;
                approve_pending_tool = false;
                if (closed_web_search_calls >= kMaxClosedWebSearchCalls) {
                    result.success = true;
                    result.output =
                        BuildWebSearchFallback(web_search_has_results, latest_web_search_output);
                    return result;
                }
                continue;
            }

            const auto command = BuildLlmToolCommand(call, mcp_tool_names);

            if (!command.success) {
                request.messages.push_back({llm::LlmRole::Tool,
                                            "Tool request rejected: " + command.error, call.name,
                                            call.id});
                task.steps.push_back("AI tool rejected: " + call.name + " (" + command.error + ")");
                ++next_tool_call_index;
                approve_pending_tool = false;
                continue;
            }

            if (RequiresExplicitAiApproval(call.name) && !approve_pending_tool) {
                pending_llm_executions_[task.id] = {request,
                                                    tool_calls,
                                                    mcp_tool_names,
                                                    next_tool_call_index,
                                                    web_search_attempts,
                                                    closed_web_search_calls,
                                                    web_search_closed,
                                                    web_search_has_results,
                                                    latest_web_search_output};
                return BuildAiPermissionResult(call, command);
            }

            const auto tool_result =
                call.name == "edit_file"
                    ? tool_dispatcher_.ExecuteEdit(command.target, command.old_text,
                                                   command.new_text, approve_pending_tool)
                    : tool_dispatcher_.Execute(command.command, approve_pending_tool);
            approve_pending_tool = false;
            if (tool_result.need_permission) {
                pending_llm_executions_[task.id] = {request,
                                                    tool_calls,
                                                    mcp_tool_names,
                                                    next_tool_call_index,
                                                    web_search_attempts,
                                                    closed_web_search_calls,
                                                    web_search_closed,
                                                    web_search_has_results,
                                                    latest_web_search_output};
                return tool_result;
            }

            std::string formatted_tool_result = FormatToolResult(tool_result);
            if (call.name == "web_search") {
                ++web_search_attempts;
                latest_web_search_output = formatted_tool_result;
                web_search_has_results = HasUsableWebSearchResults(tool_result);
                if (web_search_has_results) {
                    web_search_closed = true;
                    formatted_tool_result += kSuccessfulWebSearchInstruction;
                    RemoveLlmTool(request, "web_search");
                } else if (web_search_attempts >= kMaxEmptyWebSearchAttempts) {
                    web_search_closed = true;
                    formatted_tool_result += kExhaustedWebSearchInstruction;
                    RemoveLlmTool(request, "web_search");
                } else {
                    formatted_tool_result += kRetryWebSearchInstruction;
                }
            }

            request.messages.push_back(
                {llm::LlmRole::Tool, formatted_tool_result, call.name, call.id});
            task.steps.push_back(
                std::string(tool_result.success ? "Tool executed: " : "Tool failed: ") + call.name +
                " (" + command.command + ")");
            logger_.LogToolExecution(
                task.id, tool_result.tool_name.empty() ? call.name : tool_result.tool_name,
                command.command, tool_result.duration_ms);
            if (IsRelevantLocalMutationTool(call) && tool_result.success &&
                tool_result.has_tool_execution) {
                has_successful_mutation_tool_execution = true;
            }
            if (IsFileContentMutationTool(call) && tool_result.success &&
                tool_result.has_tool_execution) {
                has_successful_file_content_mutation = true;
            }
            if (call.name == "read_file" && tool_result.success && tool_result.has_tool_execution) {
                has_successful_file_read = true;
            }
            ++next_tool_call_index;
        }

        const auto llm_response = llm_client_->Complete(request);
        if (!llm_response.success) {
            result.error = "AI request failed: " + llm_response.error;
            return result;
        }

        if (llm_response.tool_calls.empty()) {
            const bool verified_no_file_content_change =
                requires_file_content_mutation && has_successful_file_read &&
                IndicatesNoFileContentChange(llm_response.content);
            const bool missing_required_mutation_execution =
                requires_file_content_mutation
                    ? !has_successful_file_content_mutation && !verified_no_file_content_change
                    : !has_successful_mutation_tool_execution;
            if (requires_mutation_tool && missing_required_mutation_execution &&
                mutation_tool_retries == 0) {
                request.messages.push_back({llm::LlmRole::Assistant, llm_response.content, "", ""});
                request.messages.push_back({llm::LlmRole::User, kMutationToolRetry, "", ""});
                task.steps.push_back("AI response rejected: mutation request requires a tool call");
                ++mutation_tool_retries;
                continue;
            }
            if (requires_mutation_tool && missing_required_mutation_execution) {
                result.error =
                    "AI did not successfully execute the required local tool to verify or change "
                    "the current project state. No changes were made.";
                return result;
            }
            if (llm_response.content.empty()) {
                result.error = "AI returned neither a final answer nor a tool call.";
                return result;
            }

            result.success = true;
            result.output = llm_response.content;
            return result;
        }

        request.messages.push_back(
            {llm::LlmRole::Assistant, llm_response.content, "", "", llm_response.tool_calls});
        tool_calls = llm_response.tool_calls;
        next_tool_call_index = 0;
    }
}

Task Agent::RunTask(Task task, bool permission_approved) {
    logger_.LogStateChange(task.id, ToString((task.status)), "planning");
    task.status = TaskStatus::Planning;
    task.steps.push_back("Planning task");
    task.need_permission = false;
    task.proposed_diff.clear();

    const std::string input = Trim(task.input);
    std::string context_message_type = "text";
    Task context_rerun_source;
    const bool is_context_rerun = TryLoadContextRerunCommand(input, storage_, context_rerun_source);

    if (input.empty()) {
        task.status = TaskStatus::Failed;
        task.error = "Input is empty";
        if (!context_.AddAgentOutput(task.error, task.id, "error")) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
        storage_.SaveTask(task);
        return task;
    }

    task.status = TaskStatus::Running;
    task.steps.push_back("Running task");

    logger_.LogStateChange(task.id, "planning", "running");

    if (input == "help") {
        task.result =
            "Enter a natural-language coding task when DeepSeek is configured, or use commands: "
            "help, read <file>, write <file> <text>, "
            "edit <file> <old> => <new>, shell <command>, history, "
            "history <task-id>, history clear, context, context clear, "
            "replay <task-id>, rerun <task-id>, web search <query>, "
            "ci diagnose <job-log-file>, ci rescue latest [branch], mcp servers, mcp tools, "
            "mcp call <tool> [args], exit";
        task.status = TaskStatus::Done;
    } else if (input == "context") {
        context_.Load();
        if (context_.GetLastError().empty()) {
            task.result = context_.FormatMessages();
            task.status = TaskStatus::Done;
        } else {
            task.error = context_.GetLastError();
            task.status = TaskStatus::Failed;
        }
    } else if (input == "context clear") {
        if (context_.Clear()) {
            task.result = "Context cleared.";
            task.status = TaskStatus::Done;
        } else {
            task.error = "Context clear failed.";
            task.status = TaskStatus::Failed;
        }
    } else if (is_context_rerun) {
        const std::string source_input = Trim(context_rerun_source.input);
        if (source_input == "context") {
            context_.Load();
            if (context_.GetLastError().empty()) {
                task.result = BuildRerunOutput(context_rerun_source, context_.FormatMessages());
                task.status = TaskStatus::Done;
            } else {
                task.error = "Re-run " + context_rerun_source.id +
                             " failed for input: " + context_rerun_source.input + "\n" +
                             context_.GetLastError();
                task.status = TaskStatus::Failed;
            }
        } else {
            if (context_.Clear()) {
                task.result = BuildRerunOutput(context_rerun_source, "Context cleared.");
                task.status = TaskStatus::Done;
            } else {
                task.error = "Re-run " + context_rerun_source.id +
                             " failed for input: " + context_rerun_source.input +
                             "\nContext clear failed.";
                task.status = TaskStatus::Failed;
            }
        }
    } else {
        const auto result = IsDirectCommand(input)
                                ? tool_dispatcher_.Execute(input, permission_approved)
                                : ExecuteLlmTask(task, permission_approved);

        if (result.need_permission) {
            task.status = TaskStatus::NeedPermission;
            task.need_permission = true;
            task.permission_request = result.permission_request;
            task.proposed_diff = result.proposed_diff;
            task.error = result.error;
            logger_.LogPermissionRequired(
                task.id, result.permission_request.action, result.permission_request.target,
                permission::ToString(result.permission_request.risk_level),
                result.permission_request.reason);
        } else if (result.success) {
            task.result = result.output;
            task.error.clear();
            task.permission_request = {};
            task.status = TaskStatus::Done;
            context_message_type = result.has_tool_execution ? "tool_result" : "text";
        } else {
            task.error = result.error;
            task.status = TaskStatus::Failed;
        }

        if (result.has_tool_execution) {
            logger_.LogToolExecution(task.id, result.tool_name, result.tool_params,
                                     result.duration_ms);
            task.steps.push_back(std::string(result.success ? "Tool executed: " : "Tool failed: ") +
                                 result.tool_name + " (" + result.tool_params +
                                 ", duration_ms=" + std::to_string(result.duration_ms) + ")");
        }
    }

    const bool should_record_context = !IsContextCommand(input) && !is_context_rerun;
    if (task.status == TaskStatus::Done && should_record_context) {
        if (!context_.AddAgentOutput(task.result, task.id, context_message_type)) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
        logger_.LogToolResult(task.id, task.result, true);
    } else if (task.status == TaskStatus::Done) {
        logger_.LogToolResult(task.id, task.result, true);
    } else if (task.status != TaskStatus::NeedPermission && should_record_context) {
        if (!context_.AddAgentOutput(task.error, task.id, "error")) {
            task.steps.push_back("Context warning: " + context_.GetLastError());
        }
        logger_.LogToolResult(task.id, task.error, false);
        logger_.LogError(task.id, task.error);
    } else if (task.status != TaskStatus::NeedPermission) {
        logger_.LogToolResult(task.id, task.error, false);
        logger_.LogError(task.id, task.error);
    }

    storage_.SaveTask(task);

    return task;
}

Task Agent::DenyPermission(Task task) {
    pending_llm_executions_.erase(task.id);
    const std::string previous_status = ToString(task.status);
    task.status = TaskStatus::Failed;
    task.need_permission = false;
    task.proposed_diff.clear();
    task.error = "Permission denied by user.";
    task.steps.push_back("Permission denied");

    logger_.LogStateChange(task.id, previous_status, ToString(task.status));
    logger_.LogError(task.id, task.error);
    if (!context_.AddAgentOutput(task.error, task.id, "error")) {
        task.steps.push_back("Context warning: " + context_.GetLastError());
    }
    storage_.SaveTask(task);
    return task;
}

}  // namespace devops::agent
