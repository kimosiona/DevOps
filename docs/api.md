# Internal API Draft

本项目不是 Web API 项目。本文件记录 C++ 内部模块接口和数据结构草案。

## Task

```text
Task
- id: string
- input: string
- status: waiting | planning | running | done | failed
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

## Log Event

```text
LogEvent
- task_id: string
- type: user_input | state_change | tool_call | tool_result | error
- timestamp: string
- payload: object
```
