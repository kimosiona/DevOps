# AGENTS.md

Read this file before changing the repository. It defines the final project
baseline, stable architecture, validation commands, and maintenance rules for
human contributors and future coding agents.

## Project Status

AI Coding Agent is the final-delivery Wuhan University summer DevOps practice
project. The CMake project version is `1.0.0`.

The product is a C++17 terminal TUI programming agent for controlled local
development work and GitLab CI diagnosis. Its scope is complete. Treat the
existing features, public interfaces, command behavior, and CI workflow as
frozen unless the user explicitly requests a change.

Do not reinterpret the repository as a React, FastAPI, web CRUD, or generic
backend project. Do not add frameworks, services, dependencies, or roadmap
features merely to make the project look larger.

## Product Definition

The product combines two final feature tracks:

1. **Controlled AI coding workflow**: natural-language tasks, structured tool
   calls, permissions, Diff, history, context, Skills, MCP, Web Search, and the
   multi-panel TUI Dashboard.
2. **CI Diagnosis and Red2Green Rescue**: evidence-based analysis of local logs
   or GitLab Jobs, followed by an approval-gated deterministic repair or local
   reproduction and verification plan.

The defining value is not simply access to an LLM. It is controlled execution
with evidence, explicit permissions, reviewable Diff, history, and local/remote
verification.

## Stable Runtime Architecture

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

The following boundaries are non-negotiable:

- Models may select structured tools but must not directly access files,
  processes, or the network.
- `ToolDispatcher` remains the shared command and tool-routing hub.
- Risky shell operations, AI writes/edits, and non-read-only external calls go
  through `PermissionManager` before side effects occur.
- Skill executors return internal commands to `ToolDispatcher`; they do not
  bypass permissions, logging, or task state.
- CI diagnosis and rescue planning remain side-effect free. Evidence
  collection, GitLab access, file changes, and shell execution stay in their
  controllers/tools.
- Tool results, failures, durations, Diff, and verification output must remain
  visible and traceable.

## Repository Layout

```text
config/       Permissions, Skills, and MCP server configuration
deploy/       Jenkins Pipeline and Ansible deployment files
docs/         Requirements, design, workflow, API, logging, and UML documents
include/      Public C++ headers and stable contracts
scripts/      Build, test, format, deploy, and packaging scripts
src/          Application implementation
tests/        Core tests and the MCP fixture server
.gitlab-ci.yml
CMakeLists.txt
README.md
```

The build uses the normal CMake entry point. `vcpkg.json` declares `curl` and
`nlohmann-json` for environments that use vcpkg, especially Windows; it does
not replace the standard CMake commands.

## Start Every Task Here

Run from the repository root:

```bash
git status --short --branch
git log --oneline --decorate -6
```

Never assume the current branch is `main`. Preserve unrelated modified and
untracked files. If Git reports a merge or rebase in progress, resolve or
explicitly abort that state before editing. Do not use destructive Git or file
commands without explicit user authorization.

When synchronizing an older branch, prefer an inspectable merge:

```bash
git fetch origin
git merge origin/main
```

Avoid repeatedly using editor “Sync Changes” actions while resolving conflicts;
the configured pull behavior may start an unexpected rebase.

## Build, Test, and Run

Required dependencies:

- CMake 3.16+
- A C++17 compiler
- libcurl
- nlohmann/json

Canonical validation path:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/devops_app --version
./build/devops_app --doctor
```

Run the application with either the current directory or an explicit project:

```bash
./build/devops_app
./build/devops_app --project /path/to/project
```

Equivalent scripts:

```bash
./scripts/build.sh
./scripts/test.sh
./scripts/run.sh
./scripts/package.sh
```

The project uses the Google-based `.clang-format`. Check changed C++ files with:

```bash
./scripts/format.sh --check
```

Do not hide a focused functional change inside a repository-wide formatting
commit.

## Final Runtime Behavior

### TUI and input

- `LineEditor` supports UTF-8 input, complete-character Backspace, command-name
  Tab completion, submitted-input history, and multiline input.
- `Enter` submits the buffer. `Ctrl+Enter` inserts a newline on Windows;
  `Ctrl+J` is the portable terminal fallback. `Esc` cancels input and `Ctrl+C`
  remains the terminal interrupt.
- `TerminalDashboard`, `TuiRenderer`, `TuiTheme`, and `DiffRenderer` render
  plans, output, tool calls, Diff, permissions, runtime state, and CI findings.
- `TuiDashboard` rendering is presentation-only. It must not call the Agent,
  tools, shell, files, or network.

### Commands and tools

- File commands: `read`, `write`, `edit`, `diff`.
- Shell and navigation: `shell`, `shell cd`, `pwd`, `list`, `ls`.
- State: `history`, `history <task-id>`, `history clear`, `replay`, `rerun`,
  `context`, `context clear`.
- Extensions: `skills`, `skill`, `web search`, `mcp servers`, `mcp tools`,
  `mcp call`.
- CI: `ci diagnose <log>`, `ci diagnose gitlab <job-id>`,
  `ci rescue latest [branch]`, and `ci rescue gitlab <job-id>`.

Direct writes and AI `write_file` calls preserve embedded newlines. AI
`edit_file` calls pass `path`, `old_text`, and `new_text` as structured values;
do not serialize them through the user-facing
`edit <path> <old> => <new>` syntax.

Diff state is intentionally in memory and lasts only for the current process.
History, context, and logs use the platform user-state directory.

### LLM, Web Search, Skills, and MCP

- Natural-language tasks use `LlmClient` and `DeepSeekClient`. Fixed commands
  remain local and do not call the model.
- DeepSeek defaults to a 45-second timeout and one retry. Individual tool
  results are truncated before they are returned to the model.
- Web Search uses the deterministic Mock Provider by default. Bailian is an
  optional network Provider.
- Enabled Skills are loaded from `config/skills.json` and currently include
  `file_summary`, `shell_command`, `web_search`, `build_project`, and
  `run_tests`.
- MCP supports mock, stdio, and Streamable HTTP transports. The local `demo`
  server is the reliable offline path.
- External MCP tools are not discovered during ordinary startup. Run
  `mcp tools` explicitly before expecting them in the current LLM tool list.

## Configuration and Secrets

Runtime configuration files:

- `config/permissions.json`
- `config/skills.json`
- `config/mcp_servers.json`

Installed packages resolve these files relative to the executable/package.
`--doctor` reports the executable, project, config, and state paths and verifies
the required files.

Never commit real API keys, GitLab tokens, MCP authorization headers, or user
state. Supported secret-bearing environment variables include:

- `DEEPSEEK_API_KEY`
- `DASHSCOPE_API_KEY`
- `GITLAB_TOKEN`

Path overrides are `DEVOPS_AGENT_CONFIG_DIR` and
`DEVOPS_AGENT_STATE_DIR`. Provider and timeout variables are documented in
`README.md`.

## GitLab CI/CD Contract

The final pipeline is:

```text
build_project -> test_project -> deploy_local
```

- The project macOS Shell Runner uses the `mac-shell` tag.
- `build_project` runs the format check, CMake configure, and full build in
  `build`.
- `test_project` configures `build-test`, builds `devops_tests`, and runs CTest.
- `deploy_local` waits for tests, rebuilds `devops_app` in `build-deploy`, and
  calls `scripts/deploy-local.sh`.
- Jobs do not exchange build artifacts. Do not reintroduce cross-job artifact
  downloads without first verifying authorization; this runner previously
  received coordinator `403 Forbidden` responses.
- Default-branch and tag pipelines deploy automatically. Other branches expose
  an allowed-failure manual Deploy job, so a green feature-branch Pipeline may
  show Deploy as skipped.
- `.gitlab-ci.yml` intentionally suppresses duplicate
  `merge_request_event` Pipelines on this GitLab instance. The source-branch
  Pipeline validates the same commit, and the post-merge default-branch
  Pipeline runs automatically.

CI smoke check:

```bash
ruby -e 'require "yaml"; YAML.load_file(".gitlab-ci.yml"); puts "GitLab YAML syntax: OK"'
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake -S . -B build-deploy
cmake --build build-deploy --target devops_app
scripts/deploy-local.sh build-deploy/devops_app /tmp/devops-ci-smoke ci-smoke
```

## CI Diagnosis and Rescue Contract

`RuleBasedCiDiagnosisEngine` analyzes supplied evidence only. It must not read
files, access GitLab, run commands, or render TUI output.

`CiRescuePlanner` consumes a diagnosis and workspace snapshots only. GitLab
reads, proposed Diff display, edits, permission handling, and CMake/CTest
execution remain in the controller and existing tools.

The final automatic repair recipe is deliberately narrow: it may correct one
unique, high-confidence CMake target-name typo in `.gitlab-ci.yml`. It does not
generate arbitrary repair commands from logs, create remote refs, commit, or
push. Infrastructure failures such as Runner, network, Artifact, or missing
remote refs are diagnosed without unrelated local verification.

GitLab evidence reading and local apply/verification use separate permission
requests. Preserve this separation.

## Stable Interfaces

- `include/tools/ToolDispatcher.h`: command parsing and execution routing.
- `include/permission/PermissionManager.h`: risk and approval boundary.
- `include/tui/TuiViewModel.h`: shared Agent/renderer view state. Keep
  `ViewStatus`, `plan_steps`, and enum-based `ToolCallView::status`; do not
  reintroduce older string-status or `plan` fields.
- `include/tui/TuiDashboard.h`: presentation-only dashboard contract.
- `include/diagnostics/CiDiagnosis.h`: side-effect-free diagnosis request/result
  contract.
- `include/diagnostics/CiRescue.h`: side-effect-free rescue-planning contract.
- `include/skills/` and `config/skills.json`: Skill definitions and execution.
- `include/mcp/` and `config/mcp_servers.json`: MCP protocol and server config.
- `include/runtime/RuntimePaths.h`: source-tree and installed-package path
  resolution.

Change these contracts only when the user explicitly requests an interface
change, and update every producer, consumer, test, README section, and design
document in the same change.

## Packaging Contract

`scripts/package.sh` creates Release archives through CPack. On macOS it builds
`universal2` (`arm64;x86_64`). `scripts/package-windows.ps1` builds an x64
Windows package with MSVC and vcpkg static dependencies.

Installed packages must:

- run `bin/devops_app --version` and `bin/devops_app --doctor` outside the
  source tree;
- resolve `config/*.json` from the package;
- use the current directory or `--project` as the tool workspace;
- keep history, context, and logs outside the analyzed project.

Windows claims require validation on an actual Windows/MSVC environment; do
not present script availability alone as a verified Windows artifact.

## Change and Review Policy

This is a final project baseline, not an active roadmap. Unless the user
explicitly expands scope:

- prefer documentation corrections, narrowly scoped bug fixes, and regression
  tests;
- do not add speculative features or broad dependency layers;
- do not weaken permissions, evidence collection, or verification for a faster
  demo;
- do not change CI behavior only to make one branch look green;
- keep README, workflow documentation, and actual code behavior consistent.

Before reporting a change complete:

```bash
git status --short --branch
git diff --check
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Then run the relevant manual path:

- TUI/Diff: `write` -> `diff`.
- Skills/Web/MCP: test the Mock/Demo path before external services.
- CI diagnosis/rescue: test the intended local log or disposable failed Job,
  both permission boundaries, the proposed Diff, and the final verification
  output.
- Packaging: extract the archive and run `--version` and `--doctor` outside the
  source tree.

Do not claim success for checks that were not run. Report pre-existing or
environment-specific failures directly.
