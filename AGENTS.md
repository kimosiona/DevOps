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

## Snapshot: 2026-07-16

`main` contains the complete basic AI Coding Agent loop and the repaired
GitLab Build/Test/Deploy behavior. The practical baseline is beyond the
original milestone document. Red2Green CI Rescue is merged into `main` and is
available through the `ci rescue` commands described below.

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
- Interactive input uses the built-in `LineEditor`. It accepts UTF-8 text,
  removes complete UTF-8 characters on Backspace, and completes command names
  with Tab without requiring an external readline/replxx package. `Enter`
  submits the complete input buffer, `Ctrl+Enter` inserts a newline on Windows,
  and `Ctrl+J` is the portable Linux/terminal fallback. `Esc` cancels the
  current buffer; `Up` and `Down` recall submitted inputs; `Ctrl+C` remains the normal terminal interrupt.
- Direct `write` commands and AI `write_file` calls preserve embedded newlines.
  The complete multiline content reaches `FileWriteTool` instead of stopping
  after the first line.
- AI `edit_file` calls pass `path`, `old_text`, and `new_text` directly to
  `ToolDispatcher::ExecuteEdit`; do not serialize structured edit arguments
  through the user-facing `edit <path> <old> => <new>` command syntax.
- Portable archives are produced through `scripts/package.sh`/CPack. Installed
  binaries resolve `config/*.json` relative to the package, accept
  `--project <directory>`, and keep history, context, and logs in the platform
  user-state directory. `--doctor` verifies the resolved paths.
- Skills load from `config/skills.json`. Enabled demo Skills include
  `file_summary`, `shell_command`, `web_search`, `build_project`, and
  `run_tests`. Skill executors return internal commands to `ToolDispatcher`,
  so permission, logging, and task-result handling are shared with direct
  commands.
- Web Search is implemented as a tool plus `builtin:web_search` executor.
  It uses the mock provider by default; the Bailian provider is optional.
- MCP is implemented through `McpClient`, JSON-RPC/stdin and Streamable HTTP
  transport helpers, and `config/mcp_servers.json`. `mcp servers`, `mcp tools`,
  and `mcp call <server.tool> [arguments]` are supported. Ordinary LLM tasks
  use only local demo tools and tools already discovered in the current
  session; run `mcp tools` explicitly before expecting an external MCP tool to
  appear in the LLM tool list.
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
- GitLab CI uses the project macOS shell runner tagged `mac-shell` and runs
  formatting, CMake configure, build, and CTest. In the current baseline,
  `deploy_local` rebuilds `devops_app` in `build-deploy` after tests rather
  than downloading a build artifact: this avoids the GitLab artifact-download
  403 seen on the local runner.
- On this GitLab instance, a source-branch commit can create both a passing
  branch pipeline and a duplicate `merge_request_event` pipeline that reports
  a CI configuration error. The checked-in CI configuration explicitly skips
  the latter; the source-branch pipeline remains the Merge Request's single
  build/test check, and a post-merge `main` pipeline still runs automatically.
- `ci diagnose <job-log-file>` reads evidence through `ToolDispatcher` and
  `PermissionManager`, then uses the side-effect-free
  `RuleBasedCiDiagnosisEngine`. Initial findings cover Docker image pulls,
  runner/tag pending jobs, network failures, dependencies, CMake, compilation,
  and CTest. The TUI renders a concise CI diagnosis panel plus the full report.
- `ci rescue latest [branch]` discovers the latest non-allowed failed GitLab
  Job, reuses the same collector and diagnosis engine, then asks for a second
  permission before applying any deterministic repair or running its local
  CMake/CTest reproduction plan. `ci rescue gitlab <job-id>` supports an
  explicit Job. The current automatic repair recipe only corrects a unique,
  high-confidence CMake target-name typo in `.gitlab-ci.yml`; it never commits
  or pushes.

The product differentiation is organized around two feature tracks:

1. **TUI Dashboard**: an execution cockpit for plans, conversation, tool
   timeline, Diff, permissions, runtime/context information, and CI findings.
2. **CI Diagnosis and Rescue**: evidence-based GitLab/build/test failure
   analysis plus an approval-gated path from a failed Job to a verified local
   repair.

Both tracks have shared contracts. Implementations must start from
`include/tui/TuiDashboard.h`, `include/diagnostics/CiDiagnosis.h`, and
`include/diagnostics/CiRescue.h`; change those contracts deliberately and
coordinate before changing field meanings.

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
./scripts/package.sh
```

`CMakeLists.txt` must list every new `.cpp` file. In particular,
`src/tui/DiffRenderer.cpp` and `src/tui/TuiRenderer.cpp` are both required for
the current TUI/Diff implementation.

## GitLab CI/CD Baseline

The project pipeline is intentionally:

```text
build_project -> test_project -> deploy_local
```

- `build_project` compiles the project. `test_project` rebuilds only the test
  target in `build-test` and runs CTest. Neither job needs an artifact from the
  other job.
- `deploy_local` needs successful `test_project`, then configures and builds
  `devops_app` in `build-deploy` before calling `scripts/deploy-local.sh`.
  Do not reintroduce `needs: { job: build_project, artifacts: true }` unless
  artifact authorization has been verified: the project runner received a
  coordinator `403 Forbidden` before the deploy script could start.
- Default-branch and tag pipelines deploy automatically. Other branch
  pipelines expose deploy as an allowed-failure manual job, so a green feature
  branch pipeline normally shows deploy as skipped.
- `.gitlab-ci.yml` suppresses `merge_request_event` pipelines. This is
  deliberate for the current GitLab instance: the ordinary branch pipeline
  already validates the same source SHA, while the extra MR pipeline was
  rejected as a CI configuration error.

For a CI-only smoke check, validate both the YAML and the exact deploy path:

```bash
ruby -e 'require "yaml"; YAML.load_file(".gitlab-ci.yml"); puts "GitLab YAML syntax: OK"'
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake -S . -B build-deploy
cmake --build build-deploy --target devops_app
scripts/deploy-local.sh build-deploy/devops_app /tmp/devops-ci-smoke ci-smoke
```

`gitlab-runner verify` should report the macOS shell runner as valid and alive.
After a CI configuration change, push a feature branch first: expect build and
test to pass, then merge to `main` to verify the automatic deploy job.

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
ci diagnose gitlab 12345
ci rescue latest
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
- `include/diagnostics/CiRescue.h` is the side-effect-free rescue-planning
  contract. It consumes an existing diagnosis and workspace snapshots; the
  controller must keep GitLab reads, file edits, shell execution, permissions,
  and proposed Diff display outside the planner.
- `include/mcp`, `src/mcp` own MCP protocol/config/session behavior.
- `include/skills`, `src/skills`, and `config/skills.json` own Skills.
  Dedicated Web/MCP Skills should use an executor, then return to
  `ToolDispatcher`; do not bypass permission or task handling.
- `include/permission`, `src/permission`, and `config/permissions.json` are
  owned by the permission contributor. Do not broadly rewrite them while
  implementing another feature.
- Only one person should edit `CMakeLists.txt` during merge-heavy work.

## Current Follow-up Priorities

1. Keep `ci rescue latest` covered by disposable failed GitLab Jobs and verify
   both permission prompts, the Diff, and the final CMake/CTest report.
2. Keep TUI rendering, diagnosis rules, and rescue planning independent. The
   planner and diagnosis engine must remain free of file, shell, network, and
   ANSI rendering side effects.
3. Add further repair recipes only when the match is deterministic, the Diff
   is narrow, and tests cover ambiguous/no-op cases. Do not turn arbitrary CI
   logs into generated shell commands.
4. Persist rescue evidence, plan, Diff, and verification results so a developer
   can inspect or replay a previous incident.
5. Keep Mock Web Search and demo MCP as reliable offline demos.
6. Keep README/design/milestones aligned with actual merged code and preserve
   the format check in CI.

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

For a GitLab CI change, also run the CI smoke commands above. A feature-branch
pipeline is complete when build/test pass and its manual deploy job is skipped;
the deploy job itself must be verified after the branch is merged to `main`.

The code style is Google-based `.clang-format`. If `clang-format` is available,
check with:

```bash
./scripts/format.sh --check
```

Keep bulk formatting in a separate commit. If format checking fails only on
pre-existing unrelated files, report it instead of hiding the functional diff
inside a broad reformat.
