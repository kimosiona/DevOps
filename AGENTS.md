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
8. Skill commands are resolved through `SkillRegistry` and `SkillExecutor`
   before returning to `ToolDispatcher` for normal tool execution.
9. Later stages add web search and MCP integration.

## Current Implementation Baseline

The current practical baseline is:

- `TuiApp` provides the interactive loop.
- `Agent` creates tasks and parses simple commands.
- `Task` stores task id, input, status, result, error, and steps.
- `ContextManager` stores user and agent messages.
- `FileReadTool` reads regular files.
- `FileWriteTool` writes or appends file content.
- `FileEditTool` replaces the first matching text in an existing file.
- `ShellTool` executes shell commands with cross-platform implementations:
  Windows uses `CreateProcessA`; macOS/Linux use POSIX process APIs.
- `ToolDispatcher` routes `read`, `write`, `edit`, `shell`, `run`, `history`,
  `replay`, `rerun`, `skills`, and `skill` commands.
- `PermissionManager` evaluates file and shell risks before tool execution.
- `Logger`, `HistoryStorage`, and `ReplayService` record and replay tasks.
- `SkillRegistry` loads enabled Skill metadata from `config/skills.json`.
- `SkillExecutor` is the common execution interface for all Skills.
- `CommandSkillExecutor` converts a configured `builtin:*` Skill into an
  internal command such as `read <path>` or `shell <command>`.
- `file_summary` and `shell_command` are the currently registered Skills.
- Skill-generated commands return to `ToolDispatcher`, so they use the same
  permission checks, logging, history, and result handling as direct commands.
- `CMakeLists.txt` must include every new `.cpp` file that should be compiled.
- `.clang-format` exists and is based on Google style.

Expected working demo commands:

```text
read README.md
write output.txt hello
read output.txt
edit output.txt hello => goodbye
y
shell pwd
shell rm -rf temp
n
history
replay task-1
rerun task-1
skills
skill file_summary README.md
skill shell_command pwd
exit
```

Before claiming a feature is done, build and run a small interactive check.

Current permission behavior:

- Low and medium risk operations are auto-approved.
- High risk operations ask for confirmation.
- Overwriting an existing file, writing sensitive paths, and dangerous shell
  commands such as `rm -rf`, `sudo`, or `chmod` are high risk.
- `PermissionManager` only evaluates risk. `TuiApp` owns the confirmation
  prompt, and `Agent` records approved or denied outcomes.
- Permission configuration work is currently owned by another contributor.
  Do not duplicate or broadly rewrite `include/permission`, `src/permission`,
  or `config/permissions.json` without coordinating with that owner.

Current Skill behavior:

- `skills` lists enabled entries loaded from `config/skills.json`.
- `skill file_summary <path>` currently resolves to `read <path>`. It reads the
  file but does not yet produce an AI-generated summary.
- `skill shell_command <command>` resolves to `shell <command>` and still goes
  through `PermissionManager`.
- `SkillRegistry` owns Skill metadata and executor lookup.
- `CommandSkillExecutor` owns the simple conversion from Skill arguments to an
  internal command.
- New simple command-based Skills should register another executor key instead
  of adding another `if/else` chain to `SkillRegistry::Invoke`.
- Web and MCP Skills should receive dedicated executors only after the
  corresponding Web or MCP tool is implemented.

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
- `include/skills`, `src/skills`: Skill metadata loading, executor interfaces,
  executor registration, and internal-command conversion.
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
- Skills: `include/skills`, `src/skills`, and `config/skills.json`.
- DevOps and CI: `.gitlab-ci.yml`, `deploy`, `scripts`, `docs/devops.md`.

Only one person should edit `CMakeLists.txt` during a merge-heavy task.

Recommended current split:

- Skill owner: finish Skill tests and add new executors without bypassing
  `ToolDispatcher`.
- Permission owner: continue the in-progress configuration work in
  `include/permission`, `src/permission`, and `config/permissions.json`.
- Context owner: add conversation persistence and context commands.
- Docs/demo owner: document Skill architecture, commands, configuration,
  execution flow, and demo results in `README.md` and `docs`.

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

M4 local tools and the first M5 Skill path are operational. The current focus is
to stabilize and document M5 without duplicating the permission work already in
progress.

Minimum Skill demo scope:

1. `skills` lists `file_summary` and `shell_command`.
2. `skill file_summary README.md` resolves through an executor and reads the
   file.
3. `skill shell_command pwd` executes through `ShellTool`.
4. `skill shell_command rm -rf temp` still asks for permission.
5. Unknown, disabled, unsupported, and missing-argument Skills return clear
   errors.
6. Core tests verify Registry loading, executor lookup, and command conversion.

Documentation work can proceed now:

- Update `docs/api.md` with `Skill`, `SkillInvocation`, `SkillExecutor`,
  `CommandSkillExecutor`, and `SkillRegistry`.
- Update design/UML docs with the flow:
  `TUI -> Agent -> ToolDispatcher -> SkillRegistry -> SkillExecutor ->
  ToolDispatcher -> PermissionManager -> Tool`.
- Clearly state that `file_summary` is currently a file-read alias, not an AI
  summarizer.
- Document how to add a Skill entry and register its `builtin:*` executor.

After M5 documentation and tests are stable, implement Web or MCP as separate
tools before exposing them as Skills.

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
edit output.txt hello => goodbye
shell pwd
shell rm -rf temp
skills
skill file_summary README.md
skill shell_command pwd
unknown
exit
```

If formatting check fails because existing files are not yet formatted, say that
clearly instead of mixing formatting changes into feature work.
