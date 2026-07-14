# AGENTS.md

Read this file before changing the repository. It is the handoff note for
human contributors and future Codex conversations.

## Project Identity

This is the Wuhan University summer DevOps practice project **AI Coding
Agent**. The product is a C++17 terminal TUI programming agent for local
development work. Do not reinterpret it as a React, FastAPI, web CRUD, or
generic backend project unless the user explicitly changes scope.

The intended runtime flow is:

```text
TuiApp -> Agent -> Task -> ToolDispatcher -> PermissionManager -> Tool
                                  |
                                  +-> SkillRegistry -> SkillExecutor -> ToolDispatcher
                                  +-> McpClient
```

## Snapshot: 2026-07-13

`main` contains the merged `feature/j` Diff feature, the `wmc15` TUI/Web
Search work, and the MCP client work. The practical baseline is now beyond
the original M4/M5 plan:

- Local file tools work: `read`, `write`, `edit`.
- `write` and `edit` generate an in-memory unified diff; `diff` shows the
  latest diff and `diff <path>` shows a particular file's diff during the
  same app session.
- Shell commands, per-session `shell cd <directory>`, `pwd`, `list`, and
  `ls` are implemented. Dangerous operations still go through permission
  evaluation and TUI confirmation.
- History, `history <task-id>`, `history clear`, `replay`, `rerun`, context
  display, and `context clear` are implemented.
- The multi-panel TUI uses `TuiViewModel`, `TuiRenderer`, `TuiTheme`, and
  `DiffRenderer`. `ViewStatus` and `plan_steps` are the current ViewModel
  interface; do not reintroduce `ViewStepStatus`, `plan`, or string tool
  status values.
- Skills load from `config/skills.json`. Enabled demo Skills include
  `file_summary`, `shell_command`, `web_search`, `build_project`, and
  `run_tests`. Skill executors return internal commands to `ToolDispatcher`,
  so permission, logging, and task-result handling are shared with direct
  commands.
- Web Search is implemented as a tool plus `builtin:web_search` executor.
  It uses the mock provider by default; the Bailian provider is optional.
- MCP is implemented through `McpClient`, JSON-RPC/stdin transport helpers,
  and `config/mcp_servers.json`. `mcp servers`, `mcp tools`, and
  `mcp call <server.tool> [arguments]` are supported.

This snapshot is a starting point, not a reason to assume the current branch
is `main`: always inspect Git state first.

## First Checks

Run these from the repository root before editing:

```bash
git status --short --branch
git log --oneline --decorate -6
```

Do not overwrite unrelated local changes. If Git reports a merge or rebase in
progress, finish or explicitly abort that operation before starting new work.

For a branch that is behind `origin/main`, prefer an explicit merge that is
easy to inspect:

```bash
git fetch origin
git merge origin/main
```

Avoid repeatedly clicking VS Code "Sync Changes" while conflicts are being
resolved: its configured pull behavior can start a rebase unexpectedly.

## Build, Test, and Run

The project requires CMake, a C++17 compiler, libcurl, and the CMake package
`nlohmann_json`.

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/devops_app
```

Equivalent helper scripts are available:

```bash
./scripts/build.sh
./scripts/test.sh
./scripts/run.sh
```

`CMakeLists.txt` must list every new `.cpp` file. In particular,
`src/tui/DiffRenderer.cpp` and `src/tui/TuiRenderer.cpp` are both required for
the current TUI/Diff implementation.

## Working Demo Commands

Use a disposable file name when testing write/edit commands.

```text
read README.md
write demo-output.txt hello
diff
edit demo-output.txt hello => goodbye
diff demo-output.txt
shell pwd
shell cd src
pwd
list
history
context
skills
skill file_summary README.md
skill shell_command pwd
skill web_search CMake build
mcp servers
mcp tools
mcp call demo.echo hello
exit
```

For high-risk commands such as `shell rm -rf temp`, the TUI should ask for
confirmation. Test them only with a safe disposable target.

## Web Search and MCP Configuration

Web Search defaults to the deterministic mock provider, so this works without
an API key:

```text
web search CMake build
skill web_search CMake build
```

To use Bailian, configure environment variables outside the repository; never
commit a key:

```text
WEB_SEARCH_PROVIDER=bailian
DASHSCOPE_API_KEY=<secret>
```

`DASHSCOPE_WEB_SEARCH_ENDPOINT` and `DASHSCOPE_MODEL` are optional overrides.
The real provider requires network access; mock results are the expected local
demo fallback.

MCP servers are declared in `config/mcp_servers.json`:

- `demo` is a local mock server for reliable demos.
- `filesystem` uses stdio and an `npx` command. It needs Node/npm, package
  availability, and any required network access. If it cannot start, report
  the error from `mcp servers`/`mcp tools`; do not hide or hard-code a path.

Read-only filesystem MCP tools can be auto-approved under the existing
permission policy. Other MCP calls should preserve explicit permission checks.

## Important Interfaces and Ownership

- `include/tools/ToolDispatcher.h` and `src/tools/ToolDispatcher.cpp` are the
  command-routing hub. New commands need parsing, execution, user-facing
  errors, and the appropriate permission path.
- Diff state is held by `ToolDispatcher` in memory. It intentionally does not
  survive an application restart.
- `include/tui/TuiViewModel.h` is shared by `TuiApp` and `TuiRenderer`.
  Keep `ViewStatus`, `plan_steps`, and enum-based `ToolCallView::status`
  consistent at every call site.
- `include/mcp`, `src/mcp` own MCP protocol/config/session behavior.
- `include/skills`, `src/skills`, and `config/skills.json` own Skills.
  Dedicated Web/MCP Skills should use an executor, then return to
  `ToolDispatcher`; do not bypass permission or task handling.
- `include/permission`, `src/permission`, and `config/permissions.json` are
  owned by the permission contributor. Do not broadly rewrite them while
  implementing another feature.
- Only one person should edit `CMakeLists.txt` during merge-heavy work.

## Current Follow-up Priorities

1. Add focused tests for Diff command behavior, TUI ViewModel rendering, Web
   Search error paths, and MCP stdio failure/permission cases.
2. Stabilize the public demo: document mock Web Search and demo MCP first,
   then treat real Bailian/filesystem MCP connectivity as optional integration
   checks.
3. Improve Skills without adding `if/else` chains to `SkillRegistry`; add a
   dedicated executor when a new capability needs special validation.
4. Polish the TUI only through `TuiViewModel` and renderer components, not by
   mixing presentation code into tools.
5. Keep docs (`README.md`, `docs/api.md`, `docs/design.md`) aligned whenever a
   command or configuration key changes.

## Review Checklist

Before claiming a feature or merge is complete:

```bash
git status --short --branch
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Then manually run the relevant TUI command. For a merge involving Diff or
ViewModel code, at minimum test `write -> diff`; for Web/MCP code test the
mock/demo path before relying on external services.

The code style is Google-based `.clang-format`. If `clang-format` is available,
check with:

```bash
./scripts/format.sh --check
```

Keep bulk formatting in a separate commit. If format checking fails only on
pre-existing unrelated files, report it instead of hiding the functional diff
inside a broad reformat.
