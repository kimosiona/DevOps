#Test
# AI Coding Agent

本项目是武汉大学暑期 DevOps 实践项目，选题为“AI 编程智能体”。

目标是开发一个 C++ TUI 终端应用，支持多轮对话、上下文管理、本地工具调用、
执行过程展示、日志记录与历史回放，并结合 Jenkins、Ansible 和 SonarQube
完成自动化构建、部署和代码质量检查。

## Requirements

- CMake >= 3.16
- C++17 compiler
- Windows: MSVC 2022
- macOS: Apple Clang
- Linux: GCC

## Build

```bash
cmake -S . -B build
cmake --build build
./build/devops_app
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

Agent 最多执行 8 轮“模型请求 → 工具调用 → 工具结果回传”，之后必须给出最终回答。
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

后续 AI 推理层可使用 DeepSeek API，并通过 `DEEPSEEK_API_KEY` 配置；
联网搜索与 AI 推理使用不同的 Provider 和 Key。

## Documents

- `docs/requirements.md`: 需求说明。
- `docs/design.md`: 架构设计。
- `docs/api.md`: 内部接口草案。
- `docs/devops.md`: DevOps 流程规划。
- `docs/milestones.md`: 开发里程碑。
- `docs/git-workflow.md`: Git 协作流程。
