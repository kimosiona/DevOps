# AI Coding Agent

本项目是武汉大学暑期 DevOps 实践项目，选题为“AI 编程智能体”。

这是一个 C++17 终端 AI 编程智能体，支持自然语言任务、多轮上下文、本地工具调用、
权限确认、Diff、历史回放、Web Search、Skills 和 MCP。项目使用 GitLab CI 与本地
macOS shell runner 执行 CMake 构建和 CTest。

## Current Status (2026-07-16)

基础闭环已经完成：

```text
TUI -> Agent -> LlmClient -> Tool Calls -> ToolDispatcher
                                      -> PermissionManager -> Tool
                                      -> SkillRegistry / McpClient / Web Search
                                      -> Logging / History / Context -> TUI
```

- `read`、`write`、`edit`、`diff`、`shell`、`pwd`、`list` 可用。
- DeepSeek 已接入自然语言任务，不再设置固定的模型/工具交互轮数上限。
- 安全 Shell 命令自动通过；危险命令、AI 写入和编辑保留确认。
- Web Search 支持 Mock 和百炼 Provider，并包含超时与重试。
- MCP 支持 stdio/Streamable HTTP 服务列表、工具发现和调用；本地 `demo` Server
  可稳定演示。外部工具由 `mcp tools` 显式发现，之后才会加入当前会话的 LLM 工具列表，
  避免普通对话隐式启动进程或访问网络。
- History、Replay、Rerun、Context 和结构化执行日志可用。
- GitLab CI 使用独立的 Build、Test、Deploy 阶段；每个 Job 使用独立构建目录，
  默认分支和 Tag 自动部署，功能分支可手动部署。
- Red2Green CI Rescue 可以自动寻找最近失败的 GitLab Job，生成本地复现计划，展示确定性
  修复 Diff，并在两次权限确认后应用修复和运行 CMake/CTest 验证。

## Product Differentiators

项目把基础 Agent 能力组织成两个可以独立验收的开发工作流。

### 1. TUI Dashboard（首版已实现）

`codex/tui-dashboard` 已把当前线性输出升级为执行驾驶舱：

- 项目/分支状态与 AI 运行状态；
- 计划步骤、对话结果和工具调用时间线；
- Diff、权限确认和 CI 诊断摘要；
- 模型 Provider、轮次、上下文大小、耗时和网络状态。
- 宽终端双栏、窄终端堆叠以及终端滚动区完整输出；
- UTF-8/CJK 终端列宽处理，中文内容不会破坏面板边框。
- 标题、任务状态、错误、权限风险、Diff 和网络状态使用分层颜色。

统一接口：[include/tui/TuiDashboard.h](include/tui/TuiDashboard.h)。实现者只消费
`TuiDashboardViewModel` 并渲染终端行，不得直接调用 Agent、工具、文件或网络。
下一步只补键盘事件循环和持续刷新，不再改动该共享 ViewModel 接口。

### 2. CI Diagnosis 与 Red2Green Rescue

离线日志和 GitLab API 两种证据来源均已支持：

```text
ci diagnose job.log
ci diagnose gitlab <job-id>
ci rescue latest [branch]
ci rescue gitlab <job-id>
```

命令会给出：

- 失败摘要和运行状态；
- 根因、严重级别和对应证据；
- 可重试判断和下一步建议；
- GitLab 模式会读取 Job 元数据、Pipeline 元数据和 Job Trace，并展示 Pipeline、Job、分支、
  Commit 与 URL；Trace 或 Pipeline 元数据无法读取时会明确标注证据不完整。
- 规则覆盖 Docker 拉取、Runner/tag、网络、GitLab YAML、Artifact/Cache、磁盘空间、
  平台工具链、依赖、CMake、编译和 CTest 失败。

统一接口：[include/diagnostics/CiDiagnosis.h](include/diagnostics/CiDiagnosis.h)。诊断引擎
只能分析传入的 `CiEvidence`；收集日志、读取文件、执行 Shell 必须通过
`ToolDispatcher -> PermissionManager`。

具体实现位于
[include/diagnostics/RuleBasedCiDiagnosisEngine.h](include/diagnostics/RuleBasedCiDiagnosisEngine.h)。
它是确定性、无网络、无副作用的规则引擎；GitLab API 读取由独立的
`GitLabCiEvidenceCollector` 完成，再把证据交给引擎。这样网络、权限和诊断规则彼此隔离。

`ci rescue` 在诊断之上形成“发现失败 -> 解释证据 -> 生成计划 -> 审核 Diff -> 本地验证”的
闭环。当前自动修复刻意保持窄而可靠：仅当 Job 日志中的 CMake 目标名与
`CMakeLists.txt` 中唯一的真实目标高度接近，且错误名称在 `.gitlab-ci.yml` 中只出现一次时，
才提出单行替换。GitLab 读取和本地修改分别需要确认；没有确定性修复时只运行安全复现计划，
基础设施类故障则只报告，不执行无意义的本地构建。

统一规划接口：[include/diagnostics/CiRescue.h](include/diagnostics/CiRescue.h)。
`CiRescuePlanner` 只根据诊断证据和工作区快照生成计划，不读写文件、不访问网络、不执行命令；
实际修改和验证仍由 `ToolDispatcher -> PermissionManager -> FileEditTool/ShellTool` 完成。

## Requirements

- CMake >= 3.16
- C++17 compiler
- Windows: MSVC 2022
- macOS: Apple Clang
- Linux: GCC

The built-in line editor supports UTF-8 input and command-name Tab completion without an
additional terminal-input dependency.

Interactive input can span multiple lines. Press `Enter` to submit the complete buffer,
`Ctrl+Enter` to insert a newline on Windows, or `Ctrl+J` as the portable Linux/terminal
fallback. Use `Up` and `Down` to recall submitted inputs. Press `Esc` to cancel the current buffer; `Ctrl+C` keeps its normal terminal
interrupt behavior. Direct `write` commands and AI `write_file` calls preserve embedded
newlines instead of truncating content after the first line. AI `edit_file` calls pass
`path`, `old_text`, and `new_text` as structured values, so multiline replacements and
text containing ` => ` are not damaged by command parsing.

## Build

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/devops_app
```

## Portable packages

程序支持从安装包目录读取 `config/*.json`，同时继续在启动目录或 `--project` 指定目录
中执行开发工具。History、Context 与运行日志保存在用户数据目录，不会写入被分析的项目：

- macOS：`~/Library/Application Support/DevOpsAgent`
- Windows：`%APPDATA%\\DevOpsAgent`
- Linux：`$XDG_STATE_HOME/devops-agent` 或 `~/.local/state/devops-agent`

macOS/Linux 生成 Release 压缩包；macOS 默认构建可同时运行于 Apple Silicon 与 Intel
Mac 的 `universal2` 版本：

```bash
./scripts/package.sh
```

解压后可以从任意目录运行：

```bash
bin/devops_app --doctor
bin/devops_app --project /path/to/project
```

Windows 推荐在 Windows 10/11 + Visual Studio 2022 C++ 工具链上构建，并使用静态依赖，
以减少目标机器的运行库要求。以 vcpkg 为例：

```powershell
vcpkg install curl:x64-windows-static nlohmann-json:x64-windows-static
cmake -S . -B build-package -A x64 -DBUILD_TESTING=OFF `
  -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build build-package --config Release --target devops_app
cpack --config build-package/CPackConfig.cmake -C Release -B build-package/dist
```

配置好 `VCPKG_ROOT` 后，也可以直接执行：

```powershell
.\scripts\package-windows.ps1
```

`--doctor` 会显示实际可执行文件、项目、配置和用户数据路径，并检查三个发行配置文件。
`DEVOPS_AGENT_CONFIG_DIR` 与 `DEVOPS_AGENT_STATE_DIR` 可用于覆盖默认目录。

## GitLab CI/CD

Pipeline 按以下顺序执行：

```text
build_project -> test_project -> deploy_local
```

- `build_project` 负责配置和编译，尽早发现构建问题。
- `test_project` 在独立的 `build-test` 目录重新构建测试目标并运行 CTest，避免
  Shell Runner 工作目录互相影响。测试失败会直接令 Pipeline 失败。
- `deploy_local` 只有在 Build/Test 成功后才能运行。默认分支与 Tag 自动部署，其他分支
  显示为可选的手动 Job。它会在自身的 `build-deploy` 目录重新构建 `devops_app`，不下载
  跨 Job artifact，因此不会受 GitLab artifact 下载授权失败影响；产物部署到 Runner 的
  `/tmp/devops_app/$CI_PROJECT_PATH_SLUG`，并保留按 Commit SHA 划分的 release。

当分支已有 Merge Request 时，CI 保留 source branch pipeline 作为唯一的校验结果，并跳过
该 GitLab 实例会额外创建且可能报配置错误的 merge-request pipeline；合入默认分支后仍会
自动执行 build、test 和 deploy。

本地验证部署脚本：

```bash
scripts/deploy-local.sh build/devops_app /tmp/devops_app/local local-test
```

Ansible 入口仍位于 `deploy/ansible/playbook.yml`。它现在会严格检查构建产物和部署结果，
不再忽略复制失败；需要 Runner 预先安装 `ansible-playbook` 后再接入 CI Job。

### GitLab CI Evidence Collection

本地直接诊断远程 Job 时，令牌只从环境变量读取，绝不写入配置、历史或诊断报告：

```bash
export GITLAB_API_URL="https://gitlab.example.com/api/v4"
export GITLAB_PROJECT_ID="group/project"  # 也可以是数值 Project ID
export GITLAB_TOKEN="<read_api_or_project_access_token>"
export GITLAB_CI_TIMEOUT_SECONDS=20        # 可选，5..120
export GITLAB_CI_RETRIES=1                 # 可选，0..3
./build/devops_app
```

随后运行：

```text
ci diagnose gitlab 12345
ci rescue latest
ci rescue latest main
ci rescue gitlab 12345
```

该命令是外部只读操作，仍会经过 `PermissionManager` 的显式确认。若程序运行在 GitLab Job
中，`CI_API_V4_URL`、`CI_PROJECT_ID` 和 `CI_JOB_TOKEN` 可作为对应环境变量的后备值；本地
模式优先使用 `GITLAB_*` 变量。没有网络或令牌时，继续使用 `ci diagnose <job-log-file>`
进行完全离线诊断。`ci rescue` 会先确认远程证据读取，再把本地复现步骤和可能的修复 Diff
展示给用户进行第二次确认；它不会自动提交或推送代码。

基础演示命令：

```text
read README.md
write demo-output.txt hello
diff
shell ls
ci diagnose job.log
ci diagnose gitlab 12345
ci rescue latest
skill web_search CMake build
mcp servers
mcp tools
history
context
```

## Web Search

Mock 搜索不需要网络，适合测试：

```bash
export WEB_SEARCH_PROVIDER=mock
```

真实联网搜索推荐使用阿里云百炼：

```bash
export WEB_SEARCH_PROVIDER=bailian
export DASHSCOPE_API_KEY="你的百炼 API Key"
./build/devops_app
```

可选配置：

```bash
export DASHSCOPE_MODEL=qwen-plus
export DASHSCOPE_WEB_SEARCH_ENDPOINT="https://dashscope.aliyuncs.com/api/v1/services/aigc/text-generation/generation"
export DASHSCOPE_WEB_SEARCH_TIMEOUT_SECONDS=45
export DASHSCOPE_WEB_SEARCH_RETRIES=1
```

## AI 接口框架

项目提供独立的 `LlmClient` 接口和 `DeepSeekClient` 实现。配置 API Key 后，非固定
命令格式的自然语言任务会由 Agent 发送给模型。模型可选择读取、写入、编辑文件，执行
Shell 命令，列出目录、查看工作目录或进行网页搜索；每次工具执行仍由
`ToolDispatcher` 和 `PermissionManager` 处理，写入、编辑和危险命令不会绕过确认。

Agent 不再用固定轮数中断“模型请求 → 工具调用 → 工具结果回传”。对于 Web Search，
一次搜索取得有效结果后会关闭本次任务的搜索工具并要求模型立即整理答案；连续两次没有
有效结果时也会停止搜索并明确报告 Provider/网络限制，避免模型反复改写关键词。
`read <file>`、`shell <command>`、`history` 等固定命令保持原有直接路由，不会请求模型。

DeepSeek 配置放在仓库外：

```bash
export DEEPSEEK_API_KEY="你的 DeepSeek API Key"
export DEEPSEEK_MODEL="deepseek-chat" # 可选
export DEEPSEEK_API_ENDPOINT="https://api.deepseek.com/chat/completions" # 可选
export DEEPSEEK_TIMEOUT_SECONDS=45 # 可选，范围 5～120
export DEEPSEEK_RETRIES=1 # 可选，额外重试次数，范围 0～3
```

DeepSeek 默认单次请求最多等待 45 秒。超时、连接失败、HTTP 429 和 5xx 会额外重试
1 次；工具结果在回传模型前单条最多保留 8000 个字符，避免复杂任务持续读取文件后令
请求上下文过大。

百炼搜索默认每次请求最多等待 45 秒，遇到超时、连接失败、HTTP 429 或 5xx 时重试
1 次。超时可配置为 5～120 秒，额外重试次数可配置为 0～3。请求会启用
`forced_search`，减少模型未执行联网检索而返回 0 条来源的情况。

天气等实时问题必须使用 `WEB_SEARCH_PROVIDER=bailian`。默认 `mock` Provider 只有离线
技术文档样例，不会提供真实天气；此时 Agent 会在两次空结果后说明限制，而不是无限搜索。

DeepSeek AI 推理和百炼联网搜索使用不同的 Provider 和 Key，均不得提交到仓库。

## Documents

- `docs/requirements.md`: 需求说明。
- `docs/design.md`: 架构设计。
- `docs/api.md`: 内部接口草案。
- `docs/devops.md`: DevOps 流程规划。
- `docs/milestones.md`: 开发里程碑。
- `docs/git-workflow.md`: Git 协作流程。
- `AGENTS.md`: 当前代码基线、接口边界、协作规则和下一步优先级。
