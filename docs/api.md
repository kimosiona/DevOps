# Internal API Draft

本项目不是 Web API 项目。本文件记录 C++ 内部模块接口和数据结构草案。

## Task

```text
Task
- id: string
- input: string
- status: waiting | planning | running | needPermission | done | failed
- created_at: string
- updated_at: string
```

## Tool

所有工具建议实现统一接口。

```text
Tool
- name() -> string
- description() -> string
- run(input, context) -> ToolResult
```

## ToolResult

```text
ToolResult
- success: bool
- output: string
- error: string
- proposed_diff: string
- metadata: object
```

## ToolDispatcher

```text
ToolDispatcher
- execute(input) -> ToolResult
- supports: read <path>, write <path> <text>
- supports: edit <path> <old> => <new>
- supports: shell <command>, run <command>, history, replay <task-id>
- supports: ci diagnose <log>, ci diagnose gitlab <job-id>
- supports: ci rescue latest [branch], ci rescue gitlab <job-id>
- calls PermissionManager before executing concrete tools
```

## Skill

`Skill` 是配置驱动的能力元数据，从 `config/skills.json` 加载

```text
Skill
- name: string                  
- description: string           
- executor: string              
- enabled: bool                 
- usage: string               
- arguments_required: bool     
```

配置示例：

```json
{
  "name": "file_summary",
  "description": "读取指定文件内容（当前为摘要能力的占位实现）",
  "executor": "builtin:read",
  "enabled": true,
  "usage": "skill file_summary <path>",
  "arguments_required": true
}
```

- `file_summary` 当前只是 `read <path>` 的别名，不是 AI 自动摘要。
- `shell_command` 当前转换为 `shell <command>`。
- Skill 不应直接执行危险操作。

## SkillInvocation 与 SkillExecutor

```text
SkillInvocation
- skill_name: string
- arguments: string
```

```text
SkillExecutor
- execute(skill, arguments) -> internal_command | error
```

```text
CommandSkillExecutor : SkillExecutor
- 将 builtin:* Skill 转换为内部命令
- builtin:read  -> read <arguments>
- builtin:shell -> shell <arguments>
```

`SkillRegistry` 的职责：

```text
SkillRegistry
- load(config_path) -> bool
- list_enabled() -> list<Skill>
- find(name) -> Skill | null
- register_executor(key, executor)
- invoke(name, arguments) -> internal_command | error
```

错误场景：

- Skill 不存在：`Unknown skill: <name>`
- Skill 被禁用：`Skill is disabled: <name>`
- 缺少参数：返回 `Usage: skill xxx <arg>`
- 未注册 executor：`Unsupported skill executor: <key>`

## Skill 命令接口

```text
skills
- AdvanceSkills
- BUiltinSkills
- SkillRegistry

skill <name> [arguments]
- 查找 Skill
- 校验 enabled 和参数
- 调用对应 SkillExecutor
- 得到内部命令后返回 ToolDispatcher 继续执行
```

### Web Search Skill

`WebSearchSkillExecutor` 已实现 Web Search 的 Skill 命令转换，并以
`builtin:web_search` 为执行器键注册到 `SkillRegistry`。对应配置如下：

```json
{
  "name": "web_search",
  "description": "Search for relevant sources through the Web Search tool.",
  "enabled": true,
  "command": "builtin:web_search",
  "usage": "skill web_search <query>",
  "arguments_required": true
}
```

执行器遵守以下接口契约：

```text
executor key: builtin:web_search
input:         skill web_search <query>
internal cmd:  web search <query>
empty input:   返回 Usage 错误
execution:     内部命令交回 ToolDispatcher，不直接访问网络
```

完整调用流程：

```text
skill web_search <query>
-> SkillRegistry
-> WebSearchSkillExecutor
-> web search <query>
-> ToolDispatcher
-> WebSearchTool
```

`WebSearchSkillExecutor` 只负责参数校验和内部命令生成，不直接创建
`WebSearchTool`，也不直接访问网络。底层 Web Search 支持以下 Provider：

- `mock`：离线测试数据；
- `bailian`：真实联网实现，通过 `DASHSCOPE_API_KEY` 调用百炼。

切换 Provider 不需要改变 `skill web_search <query>` 命令。百炼使用 POST JSON，
因此 `HttpClient` 同时提供 `Get` 和 `Post` 接口。百炼请求默认启用
`forced_search`；`DASHSCOPE_WEB_SEARCH_TIMEOUT_SECONDS` 控制单次超时（默认 45 秒，
范围 5～120 秒），`DASHSCOPE_WEB_SEARCH_RETRIES` 控制瞬时错误的额外重试次数
（默认 1 次，范围 0～3 次）。可重试错误包括连接/超时错误、HTTP 429 和 5xx；
鉴权和请求参数错误不会重试。

## CI Diagnosis

`CiDiagnosisEngine` 是无副作用的 CI 分析边界，只接收调用者提供的 `CiEvidence`：

```text
ci diagnose <job-log-file>
-> ToolDispatcher
-> PermissionManager(file_read)
-> FileReadTool
-> CiDiagnosisRequest
-> RuleBasedCiDiagnosisEngine
-> CiDiagnosisReport

ci diagnose gitlab <job-id>
-> ToolDispatcher
-> PermissionManager(gitlab_ci_read)
-> GitLabCiEvidenceCollector
-> Job metadata + Pipeline metadata + Job trace
-> CiDiagnosisRequest
-> RuleBasedCiDiagnosisEngine
-> CiDiagnosisReport
```

`GitLabCiEvidenceCollector` 是 Controller 层的只读证据采集器。它通过 `GITLAB_API_URL`、
`GITLAB_PROJECT_ID`、`GITLAB_TOKEN` 配置，或在 GitLab Job 内回退到 `CI_API_V4_URL`、
`CI_PROJECT_ID`、`CI_JOB_TOKEN`；令牌不会出现在返回值或报告中。Trace 缺失或超出上限时，
证据会标记为不完整。

`RuleBasedCiDiagnosisEngine` 覆盖 Docker 镜像拉取、Runner/tag 不匹配、网络、GitLab YAML、
Artifact/Cache、磁盘空间、平台工具链、缺少依赖、CMake 配置、编译/链接和 CTest 失败。报告
包含稳定的 finding code、严重级别、根因、证据索引、可重试判断和建议操作。引擎不得读取
文件、执行命令或访问网络；新的证据来源必须在 Controller 层收集后再构造
`CiDiagnosisRequest`。

### Red2Green CI Rescue

`CiRescuePlanner` 是无副作用的修复规划边界：

```text
CiRescueWorkspace
- gitlab_ci_path: string
- gitlab_ci_content: string
- cmake_content: string
- build_directory: string

CiRescuePlan
- summary: string
- steps: list<CiRescueStep>
- repair: optional<CiRepairProposal>
```

完整控制流：

```text
ci rescue latest [branch]
-> PermissionManager(gitlab_ci_read)
-> GitLabCiEvidenceCollector::FindLatestFailedJob
-> GitLabCiEvidenceCollector::Collect
-> RuleBasedCiDiagnosisEngine
-> CiRescuePlanner::CreatePlan
-> ToolResult.proposed_diff
-> PermissionManager(ci_rescue_apply)
-> FileEditTool（仅确定性修复）
-> ShellTool(cmake configure/build + ctest)
-> verification report
```

`FindLatestFailedJob` 查询项目失败 Job，可按分支过滤，并跳过 `allow_failure=true` 的记录。
当前 repair recipe 仅处理 `.gitlab-ci.yml` 中唯一出现的 CMake 目标名拼写错误。规划器不读取
文件、不访问网络、不执行命令；Controller 只有获得第二次确认后才能修改工作区并执行验证。
流程不会创建 Commit 或 Push。

## LLM Client

`LlmClient` 是模型推理的 Provider 无关边界。`DeepSeekClient` 通过现有
`HttpClient` 调用 Chat Completions API，支持普通 assistant 回复和模型返回的
function tool calls。`Agent` 对自然语言任务构造系统提示词、已保存上下文和工具
定义，不设置固定全局轮数上限：

```text
LlmClient -> tool_calls -> ToolDispatcher -> tool result -> LlmClient
```

当前模型可调用 `read_file`、`write_file`、`edit_file`、`shell_command`、
`list_files`、`get_working_directory` 和 `web_search`。工具参数会先转换为现有内部
命令；权限确认会暂停当前 Tool Call，并在用户同意后从同一轮继续执行。
一次 Web Search 返回有效结果后，后续模型请求不再暴露 `web_search`；连续两次空结果
也会关闭搜索并要求模型说明限制，防止实时问题因不断改写查询而无法结束。

```text
LlmRequest(messages, tools)
-> DeepSeekClient
-> DeepSeek Chat Completions
-> LlmResponse(content, tool_calls, usage)
```

`LlmToolCall.arguments_json` 是模型提供的未信任输入。未来 Agent 必须先校验
参数，再回到 `ToolDispatcher -> PermissionManager`，不能直接执行。

配置仅从进程环境读取：`DEEPSEEK_API_KEY`、`DEEPSEEK_MODEL`、
`DEEPSEEK_API_ENDPOINT`、`DEEPSEEK_TIMEOUT_SECONDS`（默认 45 秒，范围 5～120）和
`DEEPSEEK_RETRIES`（默认额外重试 1 次，范围 0～3）。超时、连接失败、HTTP 429 与
5xx 会重试；单条工具结果回传模型前最多保留 8000 个字符。不得把 API Key 写入配置文件、
任务历史或日志。

## Context

```text
Context
- workspace_path: string
- messages: list
- recent_files: list
- current_task_id: string
```

## Permission Check

```text
PermissionRequest
- action: string
- target: string
- risk_level: low | medium | high
- reason: string
```

```text
PermissionDecision
- allowed: bool
- message: string
```

当前策略：

- low / medium: 自动通过。
- high: 需要用户确认。
- 覆盖或编辑已有文件、敏感路径写入、危险 shell 命令按 high 处理。

## Log Event

```text
LogEvent
- task_id: string
- type: user_input | state_change | tool_call | tool_result | error
- timestamp: string
- payload: object
```

## MCP 最小接口

```text
McpClient
- list_tools() -> list<McpTool>
- call_tool(name, arguments) -> ToolResult
```

```text
McpTool
- name: string
- description: string
- input_schema: string | object
```

```text
MCP 命令
- mcp servers
- mcp tools
- mcp call <server.tool-name> [arguments]

只读 MCP 工具可以自动执行；修改型和未知 MCP 工具通过 `PermissionManager`
返回高风险确认请求，用户批准后才会调用 MCP Server。
```
