# AGENTS.md

This file is the project handoff note for Codex and human contributors. Read it
before making changes in this repository.

## Project Identity

This repository is a Wuhan University summer DevOps practice project named
`AI Coding Agent`.

The product direction is fixed unless the user explicitly changes it:

- Build a C++17 terminal TUI application.
- The app acts as an AI programming agent for local development tasks.
- Do not reinterpret this project as a React, FastAPI, web backend, or generic
  CRUD application.

The project should demonstrate an agent-style workflow:

1. A user enters a programming task in the TUI.
2. `TuiApp` sends the input to `Agent`.
3. `Agent` creates and runs a `Task`.
4. `Agent` delegates tool commands to `ToolDispatcher`.
5. `ToolDispatcher` asks `PermissionManager` to evaluate risky operations.
6. Tools such as file read/write and shell execution are selected and executed.
7. The TUI shows status, output, permission prompts, or errors.
8. Later stages add logging, history replay, web search, skills, and MCP.

## Current Implementation Baseline

The current practical baseline is:

- `TuiApp` provides the interactive loop.
- `Agent` creates tasks and parses simple commands.
- `Task` stores task id, input, status, result, error, and steps.
- `ContextManager` stores user and agent messages.
- `FileReadTool` reads regular files.
- `FileWriteTool` writes or appends file content.
- `ShellTool` executes shell commands with cross-platform implementations:
  Windows uses `CreateProcessA`; macOS/Linux use POSIX process APIs.
- `ToolDispatcher` routes `read`, `write`, `shell`, and `run` commands.
- `PermissionManager` evaluates file and shell risks before tool execution.
- `CMakeLists.txt` must include every new `.cpp` file that should be compiled.
- `.clang-format` exists and is based on Google style.

Expected working demo commands:

```text
read README.md
write output.txt hello
read output.txt
shell pwd
shell rm -rf temp
n
exit
```

Before claiming a feature is done, build and run a small interactive check.

Current permission behavior:

- Low and medium risk operations are auto-approved.
- High risk operations ask for confirmation.
- Overwriting an existing file, writing sensitive paths, and dangerous shell
  commands such as `rm -rf`, `sudo`, or `chmod` are high risk.
- `PermissionManager` currently owns the confirmation prompt. A later cleanup
  should move user interaction toward the TUI layer.

## Important First Checks

Always check the current branch and local changes first:

```bash
git status --short --branch
```

The user may switch branches between conversations. Do not assume the previous
branch is still active.

Do not overwrite uncommitted changes from other contributors. If unrelated files
are dirty, leave them alone.

## Build And Run

Use these commands from the repository root:

```bash
cmake -S . -B build
cmake --build build
./build/devops_app
```

Helper scripts may also be used:

```bash
./scripts/build.sh
./scripts/run.sh
./scripts/test.sh
```

## Formatting

The project uses clang-format with a Google-based style:

```bash
./scripts/format.sh
```

Check formatting without changing files:

```bash
./scripts/format.sh --check
```

VS Code is configured to format C/C++ files on save. The recommended extensions
are listed in `.vscode/extensions.json`.

If the team wants a pure formatting commit, run `./scripts/format.sh` in a
separate commit so formatting does not hide behavioral changes.

## Directory Responsibilities

- `src/main.cpp`: application entry point.
- `include/tui`, `src/tui`: terminal UI loop and user-facing output.
- `include/agent`, `src/agent`: task creation, command parsing, task state
  transitions, and high-level orchestration.
- `include/context`, `src/context`: conversation and local context memory.
- `include/tools`, `src/tools`: concrete tools such as file read/write, shell,
  web search, and tool dispatch.
- `include/permission`, `src/permission`: risk evaluation and user confirmation
  for dangerous operations.
- `include/logging`, `src/logging`: execution events and logs.
- `include/storage`, `src/storage`: history persistence and replay.
- `include/skills`, `src/skills`: skill registration and execution.
- `include/mcp`, `src/mcp`: MCP client integration.
- `config`: JSON configuration examples.
- `docs`: requirements, design, UML, API, DevOps, milestones, and Git workflow.
- `scripts`: local build, run, test, lint, and format helpers.
- `deploy`: Jenkins and Ansible files.

## Collaboration Boundaries

Keep work split by area to avoid conflicts:

- TUI and agent flow: `include/tui`, `src/tui`, `include/agent`, `src/agent`,
  `include/context`, `src/context`.
- Tools and permissions: `include/tools`, `src/tools`, `include/permission`,
  `src/permission`.
- Logs and history: `include/logging`, `src/logging`, `include/storage`,
  `src/storage`.
- DevOps and CI: `.gitlab-ci.yml`, `deploy`, `scripts`, `docs/devops.md`.

Only one person should edit `CMakeLists.txt` during a merge-heavy task.

Recommended current split:

- Tool flow owner: `include/tools/ToolDispatcher.h`, `src/tools/ToolDispatcher.cpp`,
  `include/agent`, `src/agent`, and TUI command text.
- Permission owner: `include/permission`, `src/permission`, and
  `config/permissions.json`.
- Shell owner: `include/tools/ShellTool.h`, `src/tools/ShellTool.cpp`, and
  cross-platform command execution checks.
- Docs/demo owner: `README.md`, `docs`, and demo scripts or test notes.

## Coding Rules

- Use C++17.
- Keep interfaces small and easy to explain.
- Prefer simple standard-library code first.
- Add source files to `CMakeLists.txt` when they should be built.
- Use `TaskStatus` consistently:
  - `Waiting`: task created but not started.
  - `Planning`: agent is analyzing the input.
  - `Running`: a tool or action is executing.
  - `NeedPermission`: dangerous action needs confirmation.
  - `Done`: task completed successfully.
  - `Failed`: task failed and `task.error` should explain why.
- Put successful output in `task.result`.
- Put failure details in `task.error`.
- Keep user-facing command output clear enough for a demo.
- Do not hard-code secrets, API keys, tokens, or private endpoints.

## Next Recommended Work

The next best milestone is a stable M4 local-tools demo.

Minimum demo scope:

1. `read README.md` succeeds.
2. `write demo.txt hello` succeeds.
3. `read demo.txt` shows the written content.
4. `write demo.txt overwrite` asks for confirmation because it overwrites.
5. `shell pwd` succeeds.
6. `shell rm -rf temp` asks for confirmation and can be denied.

Current cleanup work before adding larger features:

- Move permission confirmation I/O out of `PermissionManager` and into TUI or a
  small confirmation callback.
- Decide whether dangerous shell commands should be blocked by
  `PermissionManager`, `ShellTool`, or both. Avoid conflicting policy.
- Move hard-coded permission rules into `config/permissions.json`.
- Add focused tests or scripted demos for read/write/shell/permission behavior.
- Update UML docs in `docs/uml` based on the current code, not imagined modules.

After M4 is stable, add:

- `Logger` and `HistoryStorage` so tasks can be reviewed and replayed.
- A small file edit tool, if the team needs edit operations beyond full writes.
- Web search, skills, and MCP integration.

## Review Checklist

Before saying work is finished:

```bash
git status --short --branch
cmake -S . -B build
cmake --build build
./scripts/format.sh --check
```

Then manually try the relevant TUI commands, for example:

```text
read README.md
write output.txt hello
read output.txt
shell pwd
shell rm -rf temp
unknown
exit
```

If formatting check fails because existing files are not yet formatted, say that
clearly instead of mixing formatting changes into feature work.
