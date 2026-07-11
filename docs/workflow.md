```mermaid
flowchart LR
    T["TuiApp 接收输入"] --> A["Agent 创建 Task"]
    A --> D["ToolDispatcher 解析命令"]
    D -->|普通命令| P["PermissionManager"]
    P --> X["File / Shell 工具"]
    D -->|skill xxx| R["SkillRegistry"]
    R --> E["SkillExecutor"]
    E --> D
    D -->|mcp call| P
    P --> M["McpClient"]
    X --> A
    M --> A
    A --> L["Logger + Context + History"]
    L --> T
```
