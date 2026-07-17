# AI Coding Agent

武汉大学暑期 DevOps 实践项目。AI Coding Agent 是一个使用 C++17 开发的终端编程智能体，
面向本地开发、工具调用和 GitLab CI 故障处理。

项目的重点不是让大模型直接控制计算机，而是将任务理解、工具路由、权限确认、执行证据、
Diff、历史记录和验证结果组织成一个可审查的受控执行闭环。

当前仓库为 **v1.0.0 最终交付版本**。

## 核心能力

| 能力 | 说明 |
| --- | --- |
| TUI Dashboard | 在终端中展示任务计划、对话结果、工具时间线、Diff、权限请求、CI 诊断和运行状态 |
| 自然语言任务 | 通过 `LlmClient`/`DeepSeekClient` 理解任务并生成结构化工具调用 |
| 本地开发工具 | 读取、写入、编辑文件，浏览目录，切换工作目录并执行 Shell 命令 |
| 安全控制 | 所有风险操作统一经过 `PermissionManager`；危险命令和文件修改需要明确确认 |
| Diff 与追溯 | 写入和编辑产生统一 Diff；History、Replay、Rerun、Context 和结构化日志可用于复盘 |
| Skills | 从 `config/skills.json` 加载高层能力，并回到统一工具路由执行 |
| MCP | 支持本地 Mock、stdio 和 Streamable HTTP 工具发现与调用 |
| Web Search | 默认提供可离线演示的 Mock Provider，也可接入阿里云百炼 |
| CI Diagnosis | 分析本地日志或 GitLab Job，输出根因、证据、严重级别、可重试性和建议 |
| Red2Green CI Rescue | 发现失败 Job、生成修复或复现计划、显示 Diff，并在授权后执行本地验证 |
| 可移植打包 | 使用 CPack 生成 macOS/Linux 压缩包，并提供 Windows 打包脚本 |

## 系统架构

```text
TuiApp
  -> Agent -> Task
      -> LlmClient / DeepSeekClient
      -> ToolDispatcher
          -> PermissionManager -> File / Shell Tool
          -> SkillRegistry -> SkillExecutor -> ToolDispatcher
          -> WebSearchTool
          -> McpClient
      -> ToolResult -> Context / History / Logs -> TUI Dashboard
```

架构遵循四个原则：

1. 模型负责理解和选择工具，不直接读写本机。
2. `ToolDispatcher` 是固定命令、模型调用、Skill 和 MCP 的统一入口。
3. `PermissionManager` 在副作用发生前完成风险判断和用户确认。
4. 工具输出、错误、耗时、Diff 和验证结果必须留下可追踪证据。

详细流程与答辩图见 [docs/workflow.md](docs/workflow.md)。

## 技术栈

- C++17
- CMake 3.16+、CTest、CPack
- libcurl
- nlohmann/json
- GitLab CI/CD + macOS Shell Runner
- Jenkins Pipeline 与 Ansible 部署示例
- JSON 配置与本地历史存储

## 快速开始

### 环境要求

- CMake 3.16 或更高版本
- 支持 C++17 的编译器
- libcurl
- nlohmann/json

macOS 可使用 Homebrew 安装依赖：

```bash
brew install cmake curl nlohmann-json
```

Ubuntu/Debian 可使用：

```bash
sudo apt-get update
sudo apt-get install -y cmake g++ libcurl4-openssl-dev nlohmann-json3-dev
```

Windows 推荐 Visual Studio 2022、CMake 与 vcpkg；仓库中的 `vcpkg.json` 声明了所需依赖。

### 构建与测试

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

也可以使用脚本：

```bash
./scripts/build.sh
./scripts/test.sh
```

### 运行

```bash
./build/devops_app
```

指定需要操作的项目目录：

```bash
./build/devops_app --project /path/to/project
```

检查版本、配置目录和运行数据目录：

```bash
./build/devops_app --version
./build/devops_app --doctor
```

## 使用方式

启动后输入 `help` 查看完整帮助。常用命令如下：

| 命令 | 用途 |
| --- | --- |
| `read <path>` | 读取文件 |
| `write <path> <text>` | 写入文件并生成 Diff |
| `edit <path> <old> => <new>` | 替换文件内容并生成 Diff |
| `diff [path]` | 查看本次会话最近一次或指定文件的 Diff |
| `shell <command>` | 执行 Shell 命令 |
| `shell cd <directory>` | 修改当前会话的工具工作目录 |
| `pwd`、`list [path]`、`ls [path]` | 查看工作目录和文件 |
| `history [task-id]` | 查看任务历史或指定任务 |
| `replay <task-id>` | 回放历史任务 |
| `rerun <task-id>` | 使用原输入重新执行任务 |
| `context`、`context clear` | 查看或清理对话上下文 |
| `skills`、`skill <name> [args]` | 查看并调用 Skill |
| `web search <query>` | 使用当前 Provider 搜索 |
| `mcp servers`、`mcp tools` | 查看 MCP 服务和已发现工具 |
| `mcp call <tool> [args]` | 调用 MCP 工具 |
| `ci diagnose ...` | 诊断本地或 GitLab CI 失败 |
| `ci rescue ...` | 执行权限受控的 Red2Green 修复流程 |
| `exit`、`quit` | 退出程序 |

输入支持 UTF-8、命令名 Tab 补全和历史回忆。`Enter` 提交完整输入，Windows 下
`Ctrl+Enter` 可插入换行，其他终端可使用 `Ctrl+J`；`Esc` 取消当前输入。

## AI 与外部服务配置

所有密钥必须通过环境变量提供，不得提交到仓库。

### DeepSeek

```bash
export DEEPSEEK_API_KEY="<api-key>"
export DEEPSEEK_MODEL="deepseek-chat"                    # 可选
export DEEPSEEK_API_ENDPOINT="https://api.deepseek.com/chat/completions" # 可选
export DEEPSEEK_TIMEOUT_SECONDS=45                        # 可选，5..120
export DEEPSEEK_RETRIES=1                                 # 可选，0..3
```

没有配置 `DEEPSEEK_API_KEY` 时，固定命令、Mock Web Search、Demo MCP 和离线 CI 诊断仍可使用。

### Web Search

默认 Mock Provider 无需网络：

```bash
export WEB_SEARCH_PROVIDER=mock
```

使用阿里云百炼：

```bash
export WEB_SEARCH_PROVIDER=bailian
export DASHSCOPE_API_KEY="<api-key>"
export DASHSCOPE_MODEL="qwen-plus" # 可选
```

### MCP

MCP 服务配置位于 `config/mcp_servers.json`：

- `demo`：内置本地 Mock，用于稳定演示。
- `filesystem`：通过 stdio 启动文件系统 MCP Server，需要 Node.js/npm。
- `remote-example`：禁用状态的 Streamable HTTP 配置模板。

程序不会在普通对话中隐式发现外部 MCP 工具。需要先运行 `mcp tools`，工具才会加入当前会话
可用列表。

## CI Diagnosis 与 Red2Green Rescue

### 诊断命令

```text
ci diagnose <job-log-file>
ci diagnose gitlab <job-id>
ci rescue latest [branch]
ci rescue gitlab <job-id>
```

离线诊断直接分析日志文件。GitLab 模式需要以下环境变量：

```bash
export GITLAB_API_URL="https://gitlab.example.com/api/v4"
export GITLAB_PROJECT_ID="group/project"
export GITLAB_TOKEN="<read-api-token>"
export GITLAB_CI_TIMEOUT_SECONDS=20 # 可选，5..120
export GITLAB_CI_RETRIES=1          # 可选，0..3
```

在 GitLab Job 内部运行时，程序也可使用 `CI_API_V4_URL`、`CI_PROJECT_ID` 和
`CI_JOB_TOKEN` 作为后备值。

### Rescue 流程

```text
读取 Job/Pipeline/Trace
  -> 规则诊断
  -> 生成确定性修复或本地复现计划
  -> 展示权限请求与 Diff
  -> 执行 CMake/CTest
  -> 返回验证证据
```

远程证据读取和本地修改/执行使用两次独立权限确认。当前自动修改只处理
`.gitlab-ci.yml` 中唯一、高置信度的 CMake target 拼写错误。Runner、网络、远程 Ref、
Artifact 等基础设施故障只进行诊断，不执行无意义的本地构建。Rescue 不会自动 commit 或 push。

## GitLab CI/CD

Pipeline 固定为：

```text
build_project -> test_project -> deploy_local
```

- `build_project`：检查格式，执行 CMake 配置和完整构建。
- `test_project`：在独立的 `build-test` 目录构建 `devops_tests` 并运行 CTest。
- `deploy_local`：在 `build-deploy` 中重新构建 `devops_app`，再部署到 Runner 本地目录。
- 默认分支和 Tag 自动部署；其他分支的 Deploy 为允许失败的手动 Job。
- 当前 GitLab 实例的重复 `merge_request_event` Pipeline 被显式跳过，普通分支 Pipeline
  作为唯一 Build/Test 校验。

本地 CI 冒烟检查：

```bash
ruby -e 'require "yaml"; YAML.load_file(".gitlab-ci.yml"); puts "GitLab YAML syntax: OK"'
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## 打包与运行数据

macOS/Linux：

```bash
./scripts/package.sh
```

Windows PowerShell：

```powershell
$env:VCPKG_ROOT = "C:\vcpkg"
.\scripts\package-windows.ps1
```

安装包中的 `config/*.json` 从程序目录解析；History、Context 和日志保存在用户数据目录：

- macOS：`~/Library/Application Support/DevOpsAgent`
- Windows：`%APPDATA%\DevOpsAgent`
- Linux：`$XDG_STATE_HOME/devops-agent` 或 `~/.local/state/devops-agent`

可使用 `DEVOPS_AGENT_CONFIG_DIR` 和 `DEVOPS_AGENT_STATE_DIR` 覆盖默认路径。

## 项目结构

```text
DevOps/
├── config/        # 权限、Skills 和 MCP 配置
├── deploy/        # Jenkins 与 Ansible 配置
├── docs/          # 需求、设计、接口、流程与 UML 文档
├── include/       # C++ 公共头文件
├── scripts/       # 构建、测试、格式检查、部署和打包脚本
├── src/           # Agent、工具、TUI、CI、MCP 等实现
├── tests/         # 核心测试与 MCP 测试服务
├── .gitlab-ci.yml # GitLab Build/Test/Deploy Pipeline
├── CMakeLists.txt # 构建、测试、安装与 CPack 配置
└── AGENTS.md      # 最终基线与维护约束
```

## 文档

- [工作流与答辩说明](docs/workflow.md)
- [需求说明](docs/requirements.md)
- [架构设计](docs/design.md)
- [内部接口](docs/api.md)
- [Git 协作流程](docs/git-workflow.md)
- [运行日志说明](docs/log-information.md)
- [里程碑](docs/milestones.md)
- [UML 文档](docs/uml/)
- [维护者说明](AGENTS.md)

## 最终交付边界

本版本已经完成课程项目确定的基础编程智能体闭环、TUI Dashboard、权限系统、Skills、MCP、
Web Search、历史追溯、GitLab CI Diagnosis/Rescue、Build/Test/Deploy 和可移植打包流程。

最终版本刻意保留以下安全边界：

- 不根据任意日志生成并执行任意修复命令。
- 不绕过权限确认修改文件或执行高风险操作。
- 不自动提交或推送 CI 修复。
- 不把真实 API Key、Token 或用户运行数据写入仓库。
- Windows 打包脚本需要在真实 Windows + MSVC 环境中执行验证。
