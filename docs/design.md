# Design

## 总体架构

项目采用模块化设计，核心流程如下：

1. TUI 接收用户输入。
2. Agent 创建或更新任务状态。
3. Context 模块提供对话、文件和工作区上下文。
4. Agent 将工具类命令交给 ToolDispatcher。
5. ToolDispatcher 调用 Permission 模块检查危险操作。
6. 通过权限检查后，Tool 或 Skill 执行具体动作。
7. Logging 模块记录过程。
8. Storage 模块持久化上下文和历史。
9. TUI 展示过程输出和最终结果。

## 模块划分

### TUI

负责终端界面展示与输入处理。

职责：

- 读取用户输入。
- 使用一个 UTF-8 缓冲区保存完整的多行输入；`Enter` 提交，Windows 下
  `Ctrl+Enter` 换行，Linux 和不传递组合键状态的终端使用 `Ctrl+J` 换行。
- `Esc` 取消当前输入，`Ctrl+C` 保留终端原有的中断行为。
- 展示任务状态。
- 展示工具输出。
- 展示最终结果。

### Agent

负责任务编排。

职责：

- 维护任务生命周期。
- 处理多轮对话。
- 决定调用哪个工具或 skill。
- 汇总执行结果。

### Context

负责上下文管理。

职责：

- 保存对话历史。
- 保存当前工作目录。
- 保存最近读取或编辑的文件摘要。
- 为 Agent 提供上下文查询接口。

### Tools

负责本地能力封装。

初期工具：

- FileReadTool。
- FileWriteTool。
- `ToolDispatcher` 将 `write` 路径后的全部内容原样交给 `FileWriteTool`，
  保留直接命令和 AI `write_file` 调用中的换行。
- AI `edit_file` 的 `path`、`old_text` 和 `new_text` 使用结构化参数直接调用
  `ToolDispatcher::ExecuteEdit`，避免多行内容或 ` => ` 被命令字符串解析破坏。
- ShellTool。
- WebSearchTool。

### Skills

Skills 是面向用户的高层能力别名，而不是绕过系统的第二套工具执行通道。`SkillRegistry` 从配置加载 Skill 元数据，根据 executor 键找到 `SkillExecutor`。执行器只负责将 Skill 调用转换成内部命令；真正执行仍返回 `ToolDispatcher`。

职责：

- 加载和列出启用的 Skill；
- 校验名称、启用状态和参数；
- 按 executor 键分发到对应执行器；
- 将 Skill 调用转换为内部工具命令；
- 返回清晰的调用或配置错误。

边界：

- `SkillRegistry` 不直接读写文件、不直接执行 shell；
- `SkillExecutor` 不绕过 `ToolDispatcher`；
- 权限判断仍由 `PermissionManager` 统一负责。

### MCP

MCP 是底层外部工具接入层。MCP 工具先作为 `ToolDispatcher` 可调用的工具能力暴露；当某个 MCP 工具的使用方式稳定后，才可以由 Skill 包装成更友好的高层命令。

职责：

- 管理 MCP 工具发现与调用；
- 将 MCP 返回值统一为项目的 `ToolResult`；
- 向 `ToolDispatcher` 提供 `mcp tools` 与 `mcp call` 命令；
- 对未知工具、调用失败和协议错误返回明确错误。

外部 stdio/Streamable HTTP 服务只在显式执行 `mcp tools` 或直接调用其工具时连接。
普通 LLM 请求只复用本地 demo 与当前会话已经发现的工具，避免隐式启动进程或网络请求。

关系：

```text
直接 MCP 调用：
TUI -> Agent -> ToolDispatcher -> PermissionManager -> McpClient -> MCP Tool

Skill 包装 MCP：
TUI -> Agent -> ToolDispatcher -> SkillRegistry -> McpSkillExecutor
    -> ToolDispatcher -> PermissionManager -> McpClient -> MCP Tool
```

MCP 是底层工具能力；Skill 可以选择性封装 MCP。

替换总体数据流:

```text
普通工具：
TUI -> Agent -> ToolDispatcher -> PermissionManager -> Concrete Tool -> TUI

Skill：
TUI -> Agent -> ToolDispatcher -> SkillRegistry -> SkillExecutor
    -> ToolDispatcher -> PermissionManager -> Concrete Tool -> TUI

MCP：
TUI -> Agent -> ToolDispatcher -> PermissionManager -> McpClient -> MCP Tool -> TUI
```

- 所有最终工具执行结果统一经过日志、任务状态和历史记录。
- 高风险 shell / 文件操作仍由 `PermissionManager` 判断，TUI 负责询问用户确认。
- 已知只读 MCP 工具自动通过；修改型或未知 MCP 工具默认按高风险处理。
- 后续 MCP Skill 也必须回到 `ToolDispatcher`，保证权限、日志与错误处理一致。

### Permission

负责危险操作控制。

危险操作包括：

- 删除文件或目录。
- 覆盖重要文件。
- 执行包含 `rm`、`chmod`、`sudo` 等命令。
- 访问敏感路径。

### CI Diagnosis

CI 诊断严格分为“采集”和“分析”两层：

```text
ci diagnose <job-log-file>
  -> ToolDispatcher -> PermissionManager -> FileReadTool
  -> CiDiagnosisRequest -> RuleBasedCiDiagnosisEngine

ci diagnose gitlab <job-id>
  -> ToolDispatcher -> PermissionManager -> GitLabCiEvidenceCollector
  -> Job metadata + Pipeline metadata + Job trace
  -> CiDiagnosisRequest -> RuleBasedCiDiagnosisEngine
```

`GitLabCiEvidenceCollector` 只负责只读 HTTP 请求、重试、响应边界和证据整理。它从进程
环境读取 API 地址、项目与令牌，绝不把令牌写入输出。`RuleBasedCiDiagnosisEngine` 只分析
`CiDiagnosisRequest`，不读取文件、不访问网络、不修改 Pipeline。Trace 或 Pipeline 元数据
读取失败时，采集器仍保留可用证据并把报告标记为不完整，避免把不充分的判断伪装成结论。

### Red2Green CI Rescue

CI Rescue 复用相同的证据采集和诊断引擎，并增加无副作用的计划层：

```text
ci rescue latest [branch]
  -> PermissionManager(gitlab_ci_read)
  -> GitLabCiEvidenceCollector::FindLatestFailedJob
  -> GitLabCiEvidenceCollector::Collect
  -> RuleBasedCiDiagnosisEngine
  -> CiRescuePlanner
  -> PermissionManager(ci_rescue_apply) + proposed Diff
  -> FileEditTool（可选）-> ShellTool(CMake/CTest)
  -> Red2Green verification report
```

`CiRescuePlanner` 只消费 `CiDiagnosisReport` 与 `CiRescueWorkspace` 快照。当前唯一的自动修复
recipe 是 CMake 目标名拼写错误：只有在日志目标与唯一真实目标高度接近、错误名称在
`.gitlab-ci.yml` 中只出现一次时才生成替换 Diff。Controller 在第二次确认前不得写文件或
运行复现命令；确认后也不提交、不推送。Runner/tag、网络等基础设施故障不会触发本地构建，
避免把不可复现的远程问题误报为代码修复成功。

### Storage

初期建议使用 JSON。

可持久化内容：

- 对话历史。
- 任务记录。
- 工具调用记录。
- 用户配置。

后续如果需要复杂查询，再引入 SQLite。

### Logging

负责执行过程记录。

日志内容：

- 任务 ID。
- 用户输入。
- 状态变化。
- 工具名称。
- 工具参数摘要。
- 执行结果。
- 错误信息。

## 数据流

```text
User Input
  -> TUI
  -> Agent
  -> Context
  -> ToolDispatcher
  -> Permission
  -> Tool / Skill / MCP
  -> Logging
  -> Storage
  -> TUI Output
```

## 存储文件建议

```text
data/
  context.json
  history.json
  tool_calls.json
```

`data/` 中的真实运行数据不应提交到 Git。

### 最后加“当前能力与后续计划”

| 模块 | 当前状态 | 后续 |
| --- | --- | --- |
| Skill | 配置加载、命令型 executor 与 Web Search executor 已运行 | 增加面向具体开发场景的高层 Skill |
| MCP | stdio/Streamable HTTP 工具发现、调用和权限检查已运行 | 扩展认证方式与更多 MCP Server 配置 |
| Web | Mock 与百炼 Provider 已运行；百炼负责真实搜索 | 增加缓存与重试策略 |
| AI | `Agent` 已接入 `LlmClient`/DeepSeek；自然语言任务没有固定全局轮数上限，Web Search 通过有效结果/空结果收敛策略防止循环 | 扩展工具覆盖和模型 Provider，同时保持 `ToolDispatcher`/`PermissionManager` 风险控制 |
| CI Diagnosis | 离线与 GitLab 证据化诊断已运行；`ci rescue latest [branch]` 可发现最近失败 Job、审核确定性 Diff 并本地验证 | 扩展更多窄而可靠的修复 recipe 与救援记录回放 |
| Permission | 已统一拦截工具风险 | 不让 Skill/MCP 绕过 |
