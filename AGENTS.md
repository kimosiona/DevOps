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
4. Tools such as file read/write are selected and executed.
5. The TUI shows status, output, or errors.
6. Later stages add permissions, logging, history replay, shell tools, web
   search, skills, and MCP.

## Current Implementation Baseline

The current practical baseline is:

- `TuiApp` provides the interactive loop.
- `Agent` creates tasks and parses simple commands.
- `Task` stores task id, input, status, result, error, and steps.
- `ContextManager` stores user and agent messages.
- `FileReadTool` reads regular files.
- `FileWriteTool` writes or appends file content.
- `CMakeLists.txt` must include every new `.cpp` file that should be compiled.
- `.clang-format` exists and is based on Google style.

Expected working demo commands:

```text
read README.md
write output.txt hello
read output.txt
exit
```

Before claiming a feature is done, build and run a small interactive check.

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
  web search, and later tool dispatch.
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

The next best feature is `PermissionManager`.

Minimum useful scope:

1. Define `RiskLevel`, `PermissionRequest`, and `PermissionDecision`.
2. Treat normal file reads as low risk.
3. Treat file writes as medium risk.
4. Treat overwriting existing files, sensitive directories, `rm`, `sudo`, and
   `chmod` as high risk.
5. Make `Agent` or a future `ToolDispatcher` ask for confirmation before
   high-risk actions.

After that, add:

- `ToolDispatcher` so `Agent` does not call concrete tools directly.
- `Logger` and `HistoryStorage` so tasks can be reviewed and replayed.
- Shell tool only after permission checks exist.
- UML docs in `docs/uml` based on the current code, not imagined modules.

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
unknown
exit
```

If formatting check fails because existing files are not yet formatted, say that
clearly instead of mixing formatting changes into feature work.
