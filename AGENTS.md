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

## Snapshot: 2026-07-15

`main` contains the complete basic AI Coding Agent loop. The practical
baseline is beyond the original milestone document:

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
- Natural-language tasks use `LlmClient` and `DeepSeekClient`. The model can
  call file, shell, list, working-directory, and Web Search tools, and the
  results are returned to the model without a fixed global round limit. Web
  Search closes after one usable result or two empty attempts so the model
  must synthesize an answer instead of endlessly rewriting the query.
- AI-originated shell calls use `PermissionManager`: safe commands such as
  `ls` are auto-approved, while dangerous commands remain high risk. AI file
  writes and edits still require explicit confirmation.
- DeepSeek requests default to a 45-second timeout and one retry, configurable
  with `DEEPSEEK_TIMEOUT_SECONDS` and `DEEPSEEK_RETRIES`. Oversized individual
  tool results are truncated before being sent back to the model.
- GitLab CI uses separate `build`, `test`, and `deploy` stages on the project
  macOS shell runner tagged `mac-shell`. Build executables are passed through
  artifacts; Test rebuilds the test target in an isolated `build-test`
  directory; Deploy publishes the application from the same commit under
  `/tmp/devops_app/$CI_PROJECT_PATH_SLUG`. Default-branch and
  tag deployments are automatic, while feature-branch deployments are manual.
- `scripts/deploy-local.sh` is the reliable CI deployment path. The Ansible
  playbook is strict as well, but requires `ansible-playbook` to be installed
  on the runner before it is wired into the GitLab job.

The next product milestone has exactly two feature tracks:

1. **TUI Dashboard**: an execution cockpit for plans, conversation, tool
   timeline, Diff, permissions, runtime/context information, and CI findings.
2. **CI Diagnosis**: evidence-based GitLab/build/test failure analysis that
   reports root cause, supporting evidence, and suggested next actions.

Both tracks have shared contracts. Implementations must start from
`include/tui/TuiDashboard.h` and `include/diagnostics/CiDiagnosis.h`; change
those contracts deliberately and coordinate before changing field meanings.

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

To use DeepSeek for natural-language tasks:

```text
DEEPSEEK_API_KEY=<secret>
DEEPSEEK_MODEL=deepseek-chat                 # optional
DEEPSEEK_TIMEOUT_SECONDS=45                  # optional, 5..120
DEEPSEEK_RETRIES=1                           # optional, 0..3
```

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
- `include/tui/TuiDashboard.h` is the contract for the new dashboard. The
  renderer consumes `TuiDashboardViewModel` and returns terminal lines. It
  must not call `Agent`, `ToolDispatcher`, shell, files, or the network.
- `include/diagnostics/CiDiagnosis.h` is the contract for CI analysis. A
  controller collects evidence through existing tools and permissions; a
  `CiDiagnosisEngine` is side-effect free and only analyzes the supplied
  `CiDiagnosisRequest`.
- `include/mcp`, `src/mcp` own MCP protocol/config/session behavior.
- `include/skills`, `src/skills`, and `config/skills.json` own Skills.
  Dedicated Web/MCP Skills should use an executor, then return to
  `ToolDispatcher`; do not bypass permission or task handling.
- `include/permission`, `src/permission`, and `config/permissions.json` are
  owned by the permission contributor. Do not broadly rewrite them while
  implementing another feature.
- Only one person should edit `CMakeLists.txt` during merge-heavy work.

## Current Follow-up Priorities

1. Implement the TUI Dashboard through `TuiDashboard.h`. First deliver a
   deterministic renderer and tests; then connect it to `TuiApp`.
2. Implement the CI diagnosis engine through `CiDiagnosis.h`. Start with
   CMake/compiler, CTest, Docker image pull, runner/tag, network timeout, and
   missing dependency patterns.
3. Add a controller/command such as `doctor ci <log-file>` only after the
   diagnosis engine is tested. Evidence collection must route through
   `ToolDispatcher` and `PermissionManager`.
4. Keep the two tracks independent: TUI may display a diagnosis report but
   must not contain diagnosis rules; the diagnosis engine must not render ANSI
   output.
5. Add focused tests for dashboard rendering/input mapping and deterministic
   diagnosis findings. Keep Mock Web Search and demo MCP as reliable demos.
6. Fix the existing clang-format failure in
   `include/tools/BailianWebSearchProvider.h`, and keep README/design/milestones
   aligned with actual merged code.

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
