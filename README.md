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

项目提供独立的 `LlmClient` 接口和 `DeepSeekClient` 实现，当前用于建立模型
对话与 Tool Calls 的稳定边界；它尚未改变现有命令路由或权限策略。未来 Agent
收到模型工具调用后，仍必须回到 `ToolDispatcher` 和 `PermissionManager`。

DeepSeek 配置放在仓库外：

```bash
export DEEPSEEK_API_KEY="你的 DeepSeek API Key"
export DEEPSEEK_MODEL="deepseek-chat" # 可选
export DEEPSEEK_API_ENDPOINT="https://api.deepseek.com/chat/completions" # 可选
```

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
