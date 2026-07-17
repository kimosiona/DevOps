## 1. 总体运行工作流
```mermaid

flowchart TB
    U["开发者输入"] --> T["TUI / LineEditor"] --> A["Agent + Task 状态"]

    A --> I{"任务类型"}
    I -->|"固定命令"| D["ToolDispatcher"]
    I -->|"自然语言任务"| L["DeepSeek"]
    L -->|"结构化 Tool Call"| D

    D --> G{"能力路由"}
    G -->|"Skill"| S["SkillRegistry + SkillExecutor<br/>转换为内部命令"]
    S --> D2["回到 ToolDispatcher<br/>统一执行内部命令"]
    G -->|"直接工具"| E{"执行类型"}
    D2 --> E

    E -->|"Web Search"| W["Web Search Tool"]
    E -->|"本地工具 / MCP"| P["PermissionManager"]
    P -->|"批准或自动通过"| F["File / Shell Tool"]
    P -->|"权限检查"| M["McpClient / MCP Tool"]

    F --> R["ToolResult<br/>输出 · 错误 · 耗时"]
    M --> R
    W --> R

    R --> A2["Agent 更新 Task 状态"]
    A2 --> C["Context / History / Logs"]
    A2 --> V["TUI Dashboard<br/>计划 · 时间线 · Diff · 结果"]
    C --> V
    V --> O["开发者审核 / 继续输入"]

    classDef core fill:#fff7ed,stroke:#c2410c,stroke-width:2px,color:#172033;
    classDef guard fill:#fef9c3,stroke:#a16207,stroke-width:2px,color:#172033;
    classDef tool fill:#ecfdf5,stroke:#047857,stroke-width:2px,color:#172033;
    classDef evidence fill:#eff6ff,stroke:#1d4ed8,stroke-width:2px,color:#172033;

    class A,L,D,D2,S core;
    class P guard;
    class F,M,W tool;
    class R,A2,C,V,O evidence;
```

- 固定命令直接进入 `ToolDispatcher`，不需要请求大模型，执行更快也更确定。
- 自然语言先由模型理解；模型只能产生结构化 Tool Call，不能直接操作本机。
- Skill 是高层能力别名，执行器会把它转换回内部命令；MCP 是外部工具接入层。
- 风险操作统一经过 `PermissionManager`，结果统一进入任务状态、上下文、日志和 TUI。
- 受控执行 + 证据 + 权限 + Diff + 验证

## 2. CI Diagnosis 与 Red2Green Rescue

```mermaid
flowchart TD
    C["ci rescue latest [branch]<br/>ci rescue gitlab &lt;job-id&gt;"] --> P1{"允许读取 GitLab 证据？"}
    P1 -->|"拒绝"| S1["停止：不访问网络"]
    P1 -->|"同意"| G["GitLabCiEvidenceCollector"]

    G --> E["Job 元数据 + Pipeline 元数据 + Job Trace"]
    E --> R["RuleBasedCiDiagnosisEngine<br/>无网络 · 无文件修改 · 可测试"]
    R --> Q["根因 · 严重级别 · 证据 · 可重试性 · 建议"]
    Q --> PL["CiRescuePlanner<br/>只根据诊断与工作区快照生成计划"]

    PL --> K{"能否安全处理？"}
    K -->|"Runner / 网络 / 远程 Ref 等"| O["只报告远程原因<br/>不运行本地构建"]
    K -->|"可本地复现，无确定性修改"| RP["展示 CMake / Build / CTest 计划"]
    K -->|"target等错误"| DF["展示单行修复 Diff"]

    RP --> P2{"允许本地修改或执行？"}
    DF --> P2
    P2 -->|"拒绝"| S2["停止：工作区保持不变"]
    P2 -->|"同意"| X["FileEditTool（可选）<br/>+ ShellTool 执行 CMake / CTest"]

    X --> V{"本地验证结果"}
    V -->|"失败"| F["保留失败证据并报告"]
    V -->|"通过"| H["本地修复已验证<br/>由开发者决定 commit / push"]
```

### 两次权限确认的意义

1. `gitlab_ci_read`：允许读取远程 Job、Pipeline 和 Trace；拒绝时不产生网络访问。
2. `ci_rescue_apply`：仅当存在本地修复或复现计划时出现；允许修改文件或运行
   CMake/CTest。

如果问题是 Runner 离线、网络故障或远程分支/Tag 不存在，Rescue 只给出诊断，不会出现
第二次确认，也不会用无关的本地测试结果声称远程问题已经修复。

### 当前支持边界

| CI 问题 | 诊断 | 本地复现/验证 | 自动修改 |
| --- | --- | --- | --- |
| `.gitlab-ci.yml` 中唯一的 CMake target 拼写错误 | 支持 | 支持 | 支持单行 Diff |
| 依赖、CMake 配置、编译、CTest、平台工具链失败 | 支持 | 支持 | 不自动修改 |
| Docker、Runner/tag、网络、Artifact、Cache、磁盘、GitLab YAML | 支持 | 通常不执行 | 不自动修改 |
| 远程分支或 Tag 缺失 | 支持 | 不执行 | 不自动创建或推送分支 |

自动修复刻意保持窄范围：只有匹配唯一、Diff 足够小并且能够通过测试验证时才修改文件。
Rescue 不会自动 commit 或 push。

## 3. GitLab CI/CD 工作流

```mermaid
flowchart TB
    C["Push 分支 / Push Tag"] --> W{"Pipeline 来源"}
    W -->|"merge_request_event"| SK["跳过重复 MR Pipeline"]
    W -->|"普通分支或 Tag"| B["build_project<br/>Format + CMake Configure + Build"]

    B -->|"失败"| F["Pipeline Failed"]
    B -->|"通过"| T["test_project<br/>构建 devops_tests + CTest"]
    T -->|"失败"| F
    T -->|"通过"| D{"当前分支"}

    D -->|"main"| A["deploy_local 自动执行"]
    D -->|"功能分支"| M["deploy_local 手动<br/>allow_failure"]

    A --> DB["在 build-deploy 重新构建 devops_app"]
    M -->|"点击运行"| DB
    M -->|"不运行"| G["Build/Test 通过<br/>分支 Pipeline 仍可为绿色"]
    DB --> L["scripts/deploy-local.sh<br/>按 Commit SHA 保存 release"]
```
