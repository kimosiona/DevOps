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
- metadata: object
```

## ToolDispatcher

```text
ToolDispatcher
- execute(input) -> ToolResult
- supports: read <path>, write <path> <text>
- supports: edit <path> <old> => <new>
- supports: shell <command>, run <command>, history, replay <task-id>
- calls PermissionManager before executing concrete tools
```

## Skill

```text
Skill
- name: string
- description: string
- command: string
- args_schema: object
```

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
