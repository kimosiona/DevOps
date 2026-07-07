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
- ShellTool。
- WebSearchTool。

### Skills

负责插件式能力注册和调用。

职责：

- 读取 `config/skills.json`。
- 注册 skill 名称、描述和参数。
- 调用 skill。
- 返回结构化结果。

### MCP

MCP 接入可以放在 tools 或 skills 之上。

职责：

- 管理 MCP 服务配置。
- 调用 MCP 工具。
- 统一返回工具结果。

### Permission

负责危险操作控制。

危险操作包括：

- 删除文件或目录。
- 覆盖重要文件。
- 执行包含 `rm`、`chmod`、`sudo` 等命令。
- 访问敏感路径。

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
