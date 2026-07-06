# AGENTS.md

## Project Overview

本项目选题为“AI 编程智能体”。目标是开发一个 C++ 终端文本交互界面
（TUI）应用，能够理解用户输入的编程任务，支持多轮对话、上下文管理、
工具调用、执行过程展示，并完成本地开发场景中的常见辅助工作。

## Required Capabilities

- 任务输入与上下文管理。
- 多轮对话与任务状态跟踪。
- 本地文件读取、写入和编辑。
- Shell 命令执行与结果回显。
- Web 搜索与检索结果整理。
- Skill 注册、调用与结果管理。
- MCP 服务接入与调用。
- 执行日志记录与历史回放。
- 危险操作提示与权限控制。
- TUI 展示任务过程、工具输出和最终结果。

## Tech Stack

- Language: C++17 or later.
- Build: CMake.
- Interface: TUI terminal text interface.
- Storage: JSON first; SQLite can be introduced when query/history needs grow.
- Tooling: file I/O, process management, shell command execution, HTTP requests,
  and plugin-style tool dispatch.
- Version control: Git.
- CI/CD: Jenkins for automated build and tests; Ansible for deployment.
- Code quality: SonarQube static analysis.

## Directory Rules

- `src/`: C++ implementation files.
- `include/`: public and internal headers.
- `src/tui` and `include/tui`: terminal UI rendering and interaction.
- `src/agent` and `include/agent`: task planning, state tracking, dialogue flow.
- `src/context` and `include/context`: conversation and workspace context.
- `src/tools` and `include/tools`: local tools such as file, shell, and web tools.
- `src/skills` and `include/skills`: skill registration and dispatch.
- `src/storage` and `include/storage`: JSON or SQLite persistence.
- `src/logging` and `include/logging`: execution logs and history replay.
- `src/permission` and `include/permission`: dangerous operation checks.
- `config/`: sample JSON configuration files.
- `docs/`: requirements, design, API, DevOps, and milestone documents.
- `scripts/`: local helper scripts for build, test, lint, and run.
- `deploy/`: Jenkins and Ansible deployment files.

## Development Rules

- Keep changes small and tied to one feature or document at a time.
- Do not introduce a web frontend/backend stack unless the project topic changes.
- Do not hard-code API keys, tokens, or private endpoints.
- Read secrets from environment variables or ignored local config files.
- Add or update basic tests when adding behavior.
- Update `CMakeLists.txt` whenever new C++ source files are added.
- Before committing, run the local build and test scripts when available.
- Ask before performing destructive file operations or shell commands.
