#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <vector>

#include "agent/Agent.h"
#include "agent/Task.h"
#include "context/ContextManager.h"
#include "diagnostics/CiDiagnosis.h"
#include "diagnostics/CiRescue.h"
#include "diagnostics/GitLabCiEvidenceCollector.h"
#include "diagnostics/RuleBasedCiDiagnosisEngine.h"
#include "llm/DeepSeekClient.h"
#include "mcp/McpClient.h"
#include "permission/PermissionManager.h"
#include "permission/RiskLevel.h"
#include "skills/SkillRegistry.h"
#include "skills/WebSearchSkillExecutor.h"
#include "storage/HistoryStorage.h"
#include "storage/ReplayService.h"
#include "tools/BailianWebSearchProvider.h"
#include "tools/HttpClient.h"
#include "tools/MockWebSearchProvider.h"
#include "tools/ToolDispatcher.h"
#include "tools/WebSearchTool.h"
#include "tui/Colors.h"
#include "tui/LineEditor.h"
#include "tui/TerminalDashboard.h"
#include "tui/TuiDashboard.h"

namespace {

int failures = 0;

void Check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::string ReadTextFile(const std::string& path) {
    std::ifstream file(path);
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

std::string ReadBinaryFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

std::string JoinLines(const std::vector<std::string>& lines) {
    std::ostringstream content;
    for (const auto& line : lines) {
        content << line << '\n';
    }
    return content.str();
}

std::string EscapeJson(const std::string& value) {
    std::string escaped;
    for (char character : value) {
        if (character == '\\' || character == '"') {
            escaped.push_back('\\');
        }
        escaped.push_back(character);
    }
    return escaped;
}

class FakeHttpClient final : public devops::tools::HttpClient {
   public:
    devops::tools::HttpResponse response;
    std::vector<devops::tools::HttpResponse> get_responses;
    std::vector<devops::tools::HttpResponse> post_responses;
    mutable std::size_t get_calls = 0;
    mutable std::size_t post_calls = 0;
    mutable std::string last_url;
    mutable std::vector<std::string> get_urls;
    mutable std::vector<std::string> last_headers;
    mutable std::string last_body;

    devops::tools::HttpResponse Get(const std::string& url,
                                    const std::vector<std::string>& headers) const override {
        last_url = url;
        get_urls.push_back(url);
        last_headers = headers;
        ++get_calls;
        if (!get_responses.empty()) {
            const std::size_t index = std::min(get_calls - 1, get_responses.size() - 1);
            return get_responses[index];
        }
        return response;
    }

    devops::tools::HttpResponse Post(const std::string& url,
                                     const std::vector<std::string>& headers,
                                     const std::string& body) const override {
        last_url = url;
        last_headers = headers;
        last_body = body;
        ++post_calls;
        if (!post_responses.empty()) {
            const std::size_t index = std::min(post_calls - 1, post_responses.size() - 1);
            return post_responses[index];
        }
        return response;
    }
};

class FakeLlmClient final : public devops::llm::LlmClient {
   public:
    std::vector<devops::llm::LlmResponse> responses;
    mutable std::vector<devops::llm::LlmRequest> requests;

    std::string Name() const override {
        return "fake";
    }

    devops::llm::LlmResponse Complete(const devops::llm::LlmRequest& request) const override {
        requests.push_back(request);
        const std::size_t response_index = requests.size() - 1;
        if (response_index < responses.size()) {
            return responses[response_index];
        }

        devops::llm::LlmResponse response;
        response.error = "Fake LLM has no configured response.";
        return response;
    }
};

void UseMockWebSearchForTests() {
#ifdef _WIN32
    _putenv_s("WEB_SEARCH_PROVIDER", "mock");
#else
    setenv("WEB_SEARCH_PROVIDER", "mock", 1);
#endif
}

void SetTestEnvironment(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

void ClearTestEnvironment(const char* name) {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

}  // namespace

int main(int argc, char* argv[]) {
    namespace fs = std::filesystem;
    using devops::agent::Task;
    using devops::agent::TaskStatus;

    UseMockWebSearchForTests();

    std::error_code error_code;
    fs::remove_all("data", error_code);
    fs::remove("logs/execution.log", error_code);
    fs::remove("flow.txt", error_code);

    std::string utf8_input = "中文输入";
    Check(devops::tui::LineEditor::EraseLastUtf8Character(utf8_input),
          "line editor should erase a UTF-8 character");
    Check(utf8_input == "中文输",
          "line editor backspace should remove one complete Chinese character");
    Check(devops::tui::LineEditor::EraseLastUtf8Character(utf8_input),
          "line editor should erase consecutive UTF-8 characters");
    Check(utf8_input == "中文", "UTF-8 erasing should preserve earlier characters");

    std::string multiline_input = "first line";
    devops::tui::LineEditor::InsertNewline(multiline_input);
    multiline_input += "second line";
    Check(multiline_input == "first line\nsecond line",
          "line editor should preserve multiline input");

    std::string line_break_input = "first line\n";
    Check(devops::tui::LineEditor::EraseLastUtf8Character(line_break_input) &&
              line_break_input == "first line",
          "line editor backspace should remove a line break");

    const auto completion_callback = [](const std::string& prefix) {
        const std::vector<std::string> commands = {"help", "history", "shell"};
        std::vector<std::string> matches;
        for (const auto& command : commands) {
            if (command.rfind(prefix, 0) == 0) {
                matches.push_back(command);
            }
        }
        return matches;
    };
    const auto unique_completion =
        devops::tui::LineEditor::CompleteCommand("his", completion_callback);
    Check(unique_completion.changed && unique_completion.line == "history",
          "Tab should expand a unique command match");
    const auto multiple_completions =
        devops::tui::LineEditor::CompleteCommand("h", completion_callback);
    Check(!multiple_completions.changed && multiple_completions.matches.size() == 2,
          "Tab should retain the prefix and list multiple command matches");
    const auto argument_completion =
        devops::tui::LineEditor::CompleteCommand("shell h", completion_callback);
    Check(!argument_completion.changed && argument_completion.matches.empty(),
          "Tab completion should not replace command arguments");

    devops::tui::TerminalDashboard dashboard(false);
    devops::tui::TuiDashboardViewModel dashboard_model;
    dashboard_model.task.project.name = "AI Coding Agent";
    dashboard_model.task.project.path = "/workspace";
    dashboard_model.task.project.branch = "feature/tui";
    dashboard_model.task.plan_steps.push_back({"Inspect project", devops::tui::ViewStatus::Done});
    dashboard_model.task.tool_calls.push_back(
        {"read_file", "README.md", devops::tui::ViewStatus::Done, 12});
    dashboard_model.task.output = "终端界面已就绪";
    dashboard_model.runtime.provider = "deepseek";
    dashboard_model.runtime.model = "deepseek-chat";
    dashboard_model.runtime.context_chars = 2048;
    dashboard_model.runtime.elapsed_ms = 42;
    dashboard_model.runtime.network_status = "ready";

    const auto wide_dashboard = dashboard.Render(dashboard_model, {120, 40});
    const std::string wide_dashboard_text = JoinLines(wide_dashboard);
    Check(wide_dashboard_text.find("PROJECT") != std::string::npos,
          "TUI dashboard should render project information");
    Check(wide_dashboard_text.find("终端界面已就绪") != std::string::npos,
          "TUI dashboard should preserve UTF-8 output");
    Check(wide_dashboard_text.find("provider=deepseek") != std::string::npos,
          "TUI dashboard should render runtime information");
    Check(wide_dashboard_text.find("network=ready") != std::string::npos,
          "TUI dashboard should render network state without hiding it at normal widths");
    Check(std::any_of(wide_dashboard.begin(), wide_dashboard.end(),
                      [](const std::string& line) {
                          return line.find("PLAN") != std::string::npos &&
                                 line.find("TOOL TIMELINE") != std::string::npos;
                      }),
          "wide terminals should render plan and tool timeline side by side");

    devops::tui::TuiDashboardViewModel unlimited_round_model = dashboard_model;
    unlimited_round_model.runtime.current_round = 9;
    const std::string unlimited_round_dashboard =
        JoinLines(dashboard.Render(unlimited_round_model, {120, 40}));
    Check(unlimited_round_dashboard.find("round=9") != std::string::npos &&
              unlimited_round_dashboard.find("round=9/") == std::string::npos,
          "TUI runtime should not display a fixed round maximum when none is configured");

    devops::tui::TerminalDashboard colored_dashboard(true);
    const std::string colored_dashboard_text =
        JoinLines(colored_dashboard.Render(dashboard_model, {120, 40}));
    Check(colored_dashboard_text.find(devops::tui::Color::BrightBlue) != std::string::npos &&
              colored_dashboard_text.find(devops::tui::Color::Green) != std::string::npos,
          "TUI dashboard should color important headers and successful status markers");

    dashboard_model.permission.visible = true;
    dashboard_model.permission.request.action = "shell_exec";
    dashboard_model.permission.request.target = "rm -rf demo";
    dashboard_model.permission.request.risk_level = devops::permission::RiskLevel::High;
    dashboard_model.permission.request.reason = "destructive shell command";
    dashboard_model.task.diff = "\033[31m- old value\033[0m\n\033[32m+ new value\033[0m";
    dashboard_model.permission.diff = dashboard_model.task.diff;
    const std::string permission_dashboard = JoinLines(dashboard.Render(dashboard_model, {80, 40}));
    Check(permission_dashboard.find("PERMISSION REQUIRED") != std::string::npos,
          "TUI dashboard should render permission requests in the main layout");
    Check(permission_dashboard.find("rm -rf demo") != std::string::npos,
          "TUI permission panel should include the protected target");
    Check(permission_dashboard.find("review the proposed diff") != std::string::npos,
          "TUI permission panel should direct users to review a proposed diff");
    Check(permission_dashboard.find("- old value") != std::string::npos &&
              permission_dashboard.find('\033') == std::string::npos,
          "TUI dashboard should remove nested ANSI controls before sizing panel content");
    const std::string compact_permission_dashboard =
        JoinLines(dashboard.Render(dashboard_model, {80, 24}));
    Check(compact_permission_dashboard.find("approve with y/yes") != std::string::npos &&
              compact_permission_dashboard.find("provider=deepseek") != std::string::npos,
          "compact dashboards should preserve the complete permission and runtime panels");

    devops::tui::TuiDashboardViewModel full_output_model = dashboard_model;
    full_output_model.permission.visible = false;
    full_output_model.task.diff.clear();
    std::ostringstream long_output;
    for (int line = 1; line <= 30; ++line) {
        long_output << "完整输出第 " << line << " 行\n";
    }
    long_output << "这是一条需要自动换行但不应该被省略的很长内容，末尾标记为 COMPLETE";
    full_output_model.task.output = long_output.str();
    const std::string full_output_dashboard =
        JoinLines(dashboard.Render(full_output_model, {40, 8}));
    Check(full_output_dashboard.find("完整输出第 30 行") != std::string::npos &&
              full_output_dashboard.find("COMPLETE") != std::string::npos,
          "TUI dashboard should keep the complete output in terminal scrollback");
    Check(full_output_dashboard.find("[more]") == std::string::npos &&
              full_output_dashboard.find("dashboard clipped") == std::string::npos,
          "TUI dashboard should not hide output behind clipping placeholders");

    Check(dashboard.MapInput(":tab").kind == devops::tui::DashboardActionKind::FocusNext,
          "TUI input mapper should expose focus navigation");
    Check(
        dashboard.MapInput(":approve").kind == devops::tui::DashboardActionKind::ApprovePermission,
        "TUI input mapper should expose permission approval");
    const auto submit_action = dashboard.MapInput("read README.md");
    Check(submit_action.kind == devops::tui::DashboardActionKind::Submit &&
              submit_action.text == "read README.md",
          "TUI input mapper should preserve normal commands");

    devops::tui::TuiDashboardViewModel diagnosis_dashboard_model = dashboard_model;
    diagnosis_dashboard_model.diagnostics.visible = true;
    diagnosis_dashboard_model.diagnostics.status = devops::tui::ViewStatus::Failed;
    diagnosis_dashboard_model.diagnostics.title = "Docker image pull failed";
    diagnosis_dashboard_model.diagnostics.findings = {
        "[critical] docker_image_pull_failed - Docker image pull failed",
        "[error] network_failure - Network request failed or timed out"};
    const std::string diagnosis_dashboard_text =
        JoinLines(dashboard.Render(diagnosis_dashboard_model, {100, 30}));
    Check(diagnosis_dashboard_text.find("CI DIAGNOSIS") != std::string::npos &&
              diagnosis_dashboard_text.find("docker_image_pull_failed") != std::string::npos,
          "TUI dashboard should render structured CI diagnosis findings");

    diagnosis_dashboard_model.diagnostics.heading = "RED2GREEN CI RESCUE";
    const std::string rescue_dashboard_text =
        JoinLines(dashboard.Render(diagnosis_dashboard_model, {100, 30}));
    Check(rescue_dashboard_text.find("RED2GREEN CI RESCUE") != std::string::npos,
          "TUI dashboard should render the dedicated CI rescue heading");

    devops::diagnostics::RuleBasedCiDiagnosisEngine diagnosis_engine;
    Check(diagnosis_engine.Name() == "rule-based",
          "CI diagnosis engine should expose a stable implementation name");

    devops::diagnostics::CiDiagnosisRequest docker_diagnosis_request;
    docker_diagnosis_request.target.provider = devops::diagnostics::CiProvider::GitLab;
    docker_diagnosis_request.evidence.push_back(
        {"job_log",
         "Pulling docker image gcc:14\nWARNING: Failed to pull image with policy always: "
         "context canceled\nERROR: Job failed: failed to pull image gcc:14",
         "", 1, false});
    const auto docker_diagnosis = diagnosis_engine.Diagnose(docker_diagnosis_request);
    const auto has_docker_finding =
        std::find_if(docker_diagnosis.findings.begin(), docker_diagnosis.findings.end(),
                     [](const devops::diagnostics::CiFinding& finding) {
                         return finding.code == "docker_image_pull_failed";
                     });
    const auto has_network_finding =
        std::find_if(docker_diagnosis.findings.begin(), docker_diagnosis.findings.end(),
                     [](const devops::diagnostics::CiFinding& finding) {
                         return finding.code == "network_failure";
                     });
    Check(docker_diagnosis.status == devops::diagnostics::CiRunStatus::Failed &&
              docker_diagnosis.complete,
          "Docker pull evidence should produce a complete failed diagnosis");
    Check(has_docker_finding != docker_diagnosis.findings.end() &&
              has_docker_finding->severity == devops::diagnostics::FindingSeverity::Critical &&
              has_docker_finding->retryable,
          "Docker pull failures should be critical and retryable when appropriate");
    Check(has_network_finding != docker_diagnosis.findings.end(),
          "Docker timeout evidence should also identify the underlying network failure");

    devops::diagnostics::CiDiagnosisRequest registry_auth_request;
    registry_auth_request.evidence.push_back(
        {"job_log", "pull access denied for private/image\nERROR: Job failed", "", 1, false});
    const auto registry_auth_diagnosis = diagnosis_engine.Diagnose(registry_auth_request);
    const auto registry_auth_finding = std::find_if(
        registry_auth_diagnosis.findings.begin(), registry_auth_diagnosis.findings.end(),
        [](const devops::diagnostics::CiFinding& finding) {
            return finding.code == "docker_image_pull_failed";
        });
    Check(registry_auth_finding != registry_auth_diagnosis.findings.end() &&
              !registry_auth_finding->retryable,
          "registry access errors should not be marked retryable without a transient signal");

    devops::diagnostics::CiDiagnosisRequest runner_diagnosis_request;
    runner_diagnosis_request.evidence.push_back(
        {"job_log",
         "This job is stuck because the project doesn't have any runners online assigned to it. "
         "The job is pending.",
         "", -1, false});
    const auto runner_diagnosis = diagnosis_engine.Diagnose(runner_diagnosis_request);
    Check(runner_diagnosis.status == devops::diagnostics::CiRunStatus::Pending &&
              !runner_diagnosis.complete && !runner_diagnosis.findings.empty() &&
              runner_diagnosis.findings.front().code == "runner_unavailable",
          "pending jobs should diagnose runner availability and tag matching");

    devops::diagnostics::CiDiagnosisRequest compiler_diagnosis_request;
    compiler_diagnosis_request.evidence.push_back(
        {"cmake_output",
         "[ 2%] Building CXX object DeepSeekClient.cpp.o\n"
         "DeepSeekClient.cpp:199:25: error: redefinition of 'http_response'\n"
         "DeepSeekClient.cpp:201:23: error: no viable overloaded '='",
         "cmake --build build", 2, false});
    const auto compiler_diagnosis = diagnosis_engine.Diagnose(compiler_diagnosis_request);
    Check(compiler_diagnosis.status == devops::diagnostics::CiRunStatus::Failed &&
              std::any_of(compiler_diagnosis.findings.begin(), compiler_diagnosis.findings.end(),
                          [](const devops::diagnostics::CiFinding& finding) {
                              return finding.code == "compilation_failed";
                          }),
          "compiler errors should produce a compilation finding");

    devops::diagnostics::CiDiagnosisRequest dependency_diagnosis_request;
    dependency_diagnosis_request.evidence.push_back({"cmake_output",
                                                     "CMake Error: Could NOT find nlohmann_json",
                                                     "cmake -S . -B build", 1, false});
    const auto dependency_diagnosis = diagnosis_engine.Diagnose(dependency_diagnosis_request);
    Check(std::any_of(dependency_diagnosis.findings.begin(), dependency_diagnosis.findings.end(),
                      [](const devops::diagnostics::CiFinding& finding) {
                          return finding.code == "missing_dependency";
                      }),
          "missing CMake packages should produce a dependency finding");

    devops::diagnostics::CiDiagnosisRequest test_diagnosis_request;
    test_diagnosis_request.evidence.push_back(
        {"ctest_output",
         "1/1 Test #1: devops_core_tests ***Failed\n0% tests passed, 1 tests failed out of 1\n"
         "The following tests FAILED:\nERROR: Job failed: exit status 8",
         "ctest --test-dir build --output-on-failure", 8, false});
    const auto test_diagnosis = diagnosis_engine.Diagnose(test_diagnosis_request);
    Check(std::any_of(test_diagnosis.findings.begin(), test_diagnosis.findings.end(),
                      [](const devops::diagnostics::CiFinding& finding) {
                          return finding.code == "tests_failed";
                      }),
          "CTest failures should produce a focused test finding");

    devops::diagnostics::CiDiagnosisRequest passed_diagnosis_request;
    passed_diagnosis_request.evidence.push_back(
        {"job_log", "100% tests passed, 0 tests failed out of 1\nJob succeeded", "", 0, false});
    const auto passed_diagnosis = diagnosis_engine.Diagnose(passed_diagnosis_request);
    Check(passed_diagnosis.status == devops::diagnostics::CiRunStatus::Passed &&
              passed_diagnosis.complete && passed_diagnosis.findings.empty(),
          "successful CTest logs should not be misclassified as failures");

    devops::diagnostics::CiDiagnosisRequest unknown_failure_request;
    unknown_failure_request.evidence.push_back(
        {"job_log", "ERROR: Job failed: exit status 1", "", 1, true});
    const auto unknown_failure_diagnosis = diagnosis_engine.Diagnose(unknown_failure_request);
    Check(unknown_failure_diagnosis.status == devops::diagnostics::CiRunStatus::Failed &&
              !unknown_failure_diagnosis.complete &&
              unknown_failure_diagnosis.findings.size() == 1 &&
              unknown_failure_diagnosis.findings.front().code == "unclassified_failure",
          "unknown and truncated failures should request more evidence without claiming "
          "completeness");

    docker_diagnosis_request.max_findings = 1;
    const auto limited_diagnosis = diagnosis_engine.Diagnose(docker_diagnosis_request);
    Check(limited_diagnosis.findings.size() == 1,
          "CI diagnosis should respect the request finding limit");
    const std::string formatted_diagnosis =
        devops::diagnostics::FormatCiDiagnosisReport(docker_diagnosis, docker_diagnosis_request);
    Check(formatted_diagnosis.find("=== CI Diagnosis ===") != std::string::npos &&
              formatted_diagnosis.find("docker_image_pull_failed") != std::string::npos &&
              formatted_diagnosis.find("Evidence: #1(job_log)") != std::string::npos,
          "CI diagnosis formatter should preserve status, codes, and evidence references");

    devops::diagnostics::CiDiagnosisRequest expanded_rules_request;
    expanded_rules_request.evidence.push_back(
        {"job_log",
         "This GitLab CI configuration is invalid: jobs config should be a hash\n"
         "ERROR: could not download artifacts: coordinator 403 Forbidden\n"
         "WARNING: failed to extract cache\n"
         "fatal: No space left on device\n"
         "xcrun: error: invalid active developer path\n"
         "ERROR: Job failed: exit status 1",
         "GET /projects/42/jobs/99/trace", 1, false});
    const auto expanded_rules_diagnosis = diagnosis_engine.Diagnose(expanded_rules_request);
    const auto has_finding = [&expanded_rules_diagnosis](const std::string& code) {
        return std::any_of(expanded_rules_diagnosis.findings.begin(),
                           expanded_rules_diagnosis.findings.end(),
                           [&code](const devops::diagnostics::CiFinding& finding) {
                               return finding.code == code;
                           });
    };
    Check(has_finding("gitlab_ci_yaml_invalid") && has_finding("gitlab_artifact_access_failed") &&
              has_finding("gitlab_cache_failed") && has_finding("disk_exhausted") &&
              has_finding("platform_toolchain_mismatch"),
          "expanded CI rules should cover YAML, artifact, cache, disk, and platform failures");

    devops::diagnostics::CiDiagnosisRequest target_failure_request;
    target_failure_request.target.job_id = "314";
    target_failure_request.observed_status = devops::diagnostics::CiRunStatus::Failed;
    target_failure_request.evidence.push_back(
        {"gitlab_job_trace",
         "ninja: error: unknown target 'devops_ap'\nERROR: Job failed: exit status 1", "", 1,
         false});
    const auto target_failure_diagnosis = diagnosis_engine.Diagnose(target_failure_request);
    Check(std::any_of(target_failure_diagnosis.findings.begin(),
                      target_failure_diagnosis.findings.end(),
                      [](const devops::diagnostics::CiFinding& finding) {
                          return finding.code == "cmake_build_target_missing";
                      }),
          "unknown CMake targets should produce a deterministic diagnosis finding");

    devops::diagnostics::CiRescueWorkspace rescue_workspace;
    rescue_workspace.gitlab_ci_content =
        "build_project:\n  script:\n    - cmake --build build --target devops_ap\n"
        "deploy_local:\n  script:\n    - cmake --build build-deploy --target devops_app\n";
    rescue_workspace.cmake_content = "add_executable(devops_app src/main.cpp)\n";
    devops::diagnostics::CiRescuePlanner rescue_planner;
    const auto rescue_plan = rescue_planner.CreatePlan(target_failure_request,
                                                       target_failure_diagnosis, rescue_workspace);
    Check(rescue_plan.repair.available && rescue_plan.repair.old_text == "devops_ap" &&
              rescue_plan.repair.new_text == "devops_app" && rescue_plan.steps.size() == 3 &&
              rescue_plan.steps[1].command == "cmake --build build-ci-rescue --target devops_app" &&
              rescue_plan.repair.diff.find("-    - cmake --build build --target devops_ap") !=
                  std::string::npos &&
              rescue_plan.repair.diff.find("+    - cmake --build build --target devops_app") !=
                  std::string::npos,
          "CI rescue should propose one reviewable target fix and a CMake/CTest verification "
          "plan");
    Check(
        devops::diagnostics::FormatCiRescuePlan(rescue_plan)
                .find("ctest --test-dir build-ci-rescue --output-on-failure") != std::string::npos,
        "formatted CI rescue plans should expose every command before approval");

    devops::diagnostics::CiDiagnosisRequest make_target_failure_request;
    make_target_failure_request.observed_status = devops::diagnostics::CiRunStatus::Failed;
    make_target_failure_request.evidence.push_back(
        {"gitlab_job_trace",
         "make: *** No rule to make target `devops_test'.  Stop.\n"
         "ERROR: Job failed: exit status 2",
         "", 1, false});
    const auto make_target_diagnosis = diagnosis_engine.Diagnose(make_target_failure_request);
    devops::diagnostics::CiRescueWorkspace make_rescue_workspace;
    make_rescue_workspace.gitlab_ci_content =
        "test_project:\n  script:\n    - cmake --build build-test --target devops_test\n";
    make_rescue_workspace.cmake_content = "add_executable(devops_tests tests/CoreTests.cpp)\n";
    const auto make_rescue_plan = rescue_planner.CreatePlan(
        make_target_failure_request, make_target_diagnosis, make_rescue_workspace);
    Check(make_rescue_plan.repair.available && make_rescue_plan.repair.old_text == "devops_test" &&
              make_rescue_plan.repair.new_text == "devops_tests",
          "CI rescue should parse GNU Make's backtick/apostrophe target quoting");

    auto ambiguous_rescue_workspace = rescue_workspace;
    ambiguous_rescue_workspace.cmake_content =
        "add_custom_target(devops_app)\nadd_custom_target(devops_at)\n";
    const auto ambiguous_rescue_plan = rescue_planner.CreatePlan(
        target_failure_request, target_failure_diagnosis, ambiguous_rescue_workspace);
    Check(!ambiguous_rescue_plan.repair.available,
          "CI rescue should not guess when multiple CMake targets are equally close");

    auto repeated_rescue_workspace = rescue_workspace;
    repeated_rescue_workspace.gitlab_ci_content +=
        "deploy_local:\n  script:\n    - cmake --build build --target devops_ap\n";
    const auto repeated_rescue_plan = rescue_planner.CreatePlan(
        target_failure_request, target_failure_diagnosis, repeated_rescue_workspace);
    Check(!repeated_rescue_plan.repair.available,
          "CI rescue should not auto-edit a target name that appears more than once");

    const auto infrastructure_rescue_plan =
        rescue_planner.CreatePlan(docker_diagnosis_request, docker_diagnosis, rescue_workspace);
    Check(!infrastructure_rescue_plan.repair.available && infrastructure_rescue_plan.steps.empty(),
          "CI rescue should not run local build commands for infrastructure-only failures");

    devops::diagnostics::CiDiagnosisRequest missing_ref_request;
    missing_ref_request.target.provider = devops::diagnostics::CiProvider::GitLab;
    missing_ref_request.target.branch = "demo-red2green";
    missing_ref_request.evidence.push_back(
        {"gitlab_job_trace",
         "Getting source from Git repository\n"
         "fatal: couldn't find remote ref refs/heads/demo-red2green\n"
         "ERROR: Job failed: exit status 128",
         "GET /projects/42/jobs/28100/trace", 128, false});
    const auto missing_ref_diagnosis = diagnosis_engine.Diagnose(missing_ref_request);
    const auto missing_ref_finding =
        std::find_if(missing_ref_diagnosis.findings.begin(), missing_ref_diagnosis.findings.end(),
                     [](const devops::diagnostics::CiFinding& finding) {
                         return finding.code == "git_remote_ref_missing";
                     });
    Check(missing_ref_diagnosis.status == devops::diagnostics::CiRunStatus::Failed &&
              missing_ref_finding != missing_ref_diagnosis.findings.end() &&
              !missing_ref_finding->retryable,
          "missing Git refs should be diagnosed as a non-retryable source-fetch failure");
    const auto missing_ref_rescue_plan =
        rescue_planner.CreatePlan(missing_ref_request, missing_ref_diagnosis, rescue_workspace);
    Check(!missing_ref_rescue_plan.repair.available && missing_ref_rescue_plan.steps.empty() &&
              missing_ref_rescue_plan.summary.find("demo-red2green") != std::string::npos,
          "CI rescue should not run local verification or claim success when the remote ref is "
          "missing");

    auto gitlab_http = std::make_shared<FakeHttpClient>();
    gitlab_http->get_responses = {
        {true, false, 200,
         R"({"id":42,"status":"failed","ref":"main","commit":{"id":"abc123"},"pipeline":{"id":77},"web_url":"https://gitlab.example/jobs/42"})",
         ""},
        {true, false, 200, "Running with gitlab-runner\nERROR: No space left on device\n", ""},
        {true, false, 200,
         R"({"id":77,"status":"failed","web_url":"https://gitlab.example/pipelines/77"})", ""},
    };
    devops::diagnostics::GitLabCiConfig gitlab_config;
    gitlab_config.api_url = "https://gitlab.example/api/v4";
    gitlab_config.project_id = "group/project";
    gitlab_config.token = "test-token";
    gitlab_config.authorization_header = "PRIVATE-TOKEN";
    devops::diagnostics::GitLabCiEvidenceCollector gitlab_collector(gitlab_config, gitlab_http);
    Check(gitlab_collector.ValidateConfiguration().empty(),
          "GitLab evidence collector should accept complete explicit configuration");

    auto failed_jobs_http = std::make_shared<FakeHttpClient>();
    failed_jobs_http->get_responses = {
        {true, false, 200,
         R"json([{"id":99,"status":"failed","ref":"feature/red","allow_failure":true},{"id":98,"status":"failed","ref":"other","allow_failure":false},{"id":97,"name":"test_project","stage":"test","status":"failed","ref":"feature/red","allow_failure":false,"pipeline":{"id":71},"web_url":"https://gitlab.example/jobs/97"}])json",
         ""},
    };
    devops::diagnostics::GitLabCiEvidenceCollector failed_jobs_collector(gitlab_config,
                                                                         failed_jobs_http);
    const auto latest_failed_job = failed_jobs_collector.FindLatestFailedJob({"feature/red", 20});
    Check(latest_failed_job.success && latest_failed_job.job.job_id == "97" &&
              latest_failed_job.job.name == "test_project" &&
              latest_failed_job.job.pipeline_id == "71" &&
              failed_jobs_http->last_url.find("scope%5B%5D=failed") != std::string::npos,
          "CI rescue discovery should skip allowed failures and select the latest failed job on "
          "the requested branch");
    const auto gitlab_evidence = gitlab_collector.Collect({"42", 1024});
    Check(gitlab_evidence.success &&
              gitlab_evidence.diagnosis_request.target.provider ==
                  devops::diagnostics::CiProvider::GitLab &&
              gitlab_evidence.diagnosis_request.target.pipeline_id == "77" &&
              gitlab_evidence.diagnosis_request.target.job_id == "42" &&
              gitlab_evidence.diagnosis_request.target.pipeline_url ==
                  "https://gitlab.example/pipelines/77" &&
              gitlab_evidence.diagnosis_request.evidence.size() == 3,
          "GitLab evidence collector should combine job metadata, trace, and pipeline metadata");
    Check(gitlab_http->get_urls.size() == 3 &&
              gitlab_http->get_urls.front().find("projects/group%2Fproject/jobs/42") !=
                  std::string::npos &&
              std::find(gitlab_http->last_headers.begin(), gitlab_http->last_headers.end(),
                        "PRIVATE-TOKEN: test-token") != gitlab_http->last_headers.end(),
          "GitLab collector should encode project paths and send the configured authorization "
          "header");
    const auto collected_diagnosis = diagnosis_engine.Diagnose(gitlab_evidence.diagnosis_request);
    const std::string collected_report = devops::diagnostics::FormatCiDiagnosisReport(
        collected_diagnosis, gitlab_evidence.diagnosis_request);
    Check(std::any_of(collected_diagnosis.findings.begin(), collected_diagnosis.findings.end(),
                      [](const devops::diagnostics::CiFinding& finding) {
                          return finding.code == "disk_exhausted";
                      }),
          "GitLab-collected job traces should flow through the deterministic diagnosis engine");
    Check(collected_report.find("Provider: GitLab") != std::string::npos &&
              collected_report.find("Pipeline: 77") != std::string::npos &&
              collected_report.find("Job: 42") != std::string::npos,
          "formatted GitLab diagnoses should expose traceable pipeline and job identifiers");

    auto partial_gitlab_http = std::make_shared<FakeHttpClient>();
    partial_gitlab_http->get_responses = {
        {true, false, 200, R"({"id":42,"status":"failed","pipeline":{"id":77}})", ""},
        {true, false, 200, "ERROR: Job failed: exit status 1\n", ""},
        {true, false, 403, "{\"message\":\"403 Forbidden\"}", ""},
    };
    devops::diagnostics::GitLabCiEvidenceCollector partial_gitlab_collector(gitlab_config,
                                                                            partial_gitlab_http);
    const auto partial_gitlab_evidence = partial_gitlab_collector.Collect({"42", 1024});
    const auto partial_gitlab_report =
        diagnosis_engine.Diagnose(partial_gitlab_evidence.diagnosis_request);
    Check(partial_gitlab_evidence.success && !partial_gitlab_evidence.warnings.empty() &&
              !partial_gitlab_evidence.diagnosis_request.evidence.empty() &&
              partial_gitlab_evidence.diagnosis_request.evidence.back().truncated &&
              !partial_gitlab_report.complete,
          "missing GitLab pipeline metadata should preserve partial evidence and mark diagnosis "
          "incomplete");

    devops::diagnostics::GitLabCiConfig incomplete_gitlab_config;
    devops::diagnostics::GitLabCiEvidenceCollector incomplete_gitlab_collector(
        incomplete_gitlab_config, gitlab_http);
    Check(
        !incomplete_gitlab_collector.ValidateConfiguration().empty(),
        "GitLab evidence collector should reject incomplete configuration before making requests");

    devops::tools::ToolDispatcher dispatcher;

    {
        std::ofstream ci_log("ci-job.log");
        ci_log << "Pulling docker image gcc:14\n"
               << "ERROR: Job failed: failed to pull image gcc:14: context canceled\n";
    }
    const auto ci_diagnosis_command = dispatcher.Execute("ci diagnose ci-job.log");
    Check(ci_diagnosis_command.success && ci_diagnosis_command.has_tool_execution &&
              ci_diagnosis_command.tool_name == "CiDiagnosisEngine" &&
              ci_diagnosis_command.output.find("docker_image_pull_failed") != std::string::npos,
          "ci diagnose should read a job log and return a structured report");
    const auto missing_ci_argument = dispatcher.Execute("ci diagnose");
    Check(!missing_ci_argument.success &&
              missing_ci_argument.error.find("ci diagnose <job-log-file>") != std::string::npos,
          "ci diagnose should reject a missing log path with usage guidance");
    const auto missing_gitlab_ci_argument = dispatcher.Execute("ci diagnose gitlab");
    Check(!missing_gitlab_ci_argument.success &&
              missing_gitlab_ci_argument.error == "Usage: ci diagnose gitlab <job-id>",
          "GitLab CI diagnosis should reject a missing job ID with usage guidance");
    const auto missing_ci_rescue_argument = dispatcher.Execute("ci rescue");
    Check(!missing_ci_rescue_argument.success &&
              missing_ci_rescue_argument.error.find("ci rescue latest") != std::string::npos,
          "CI rescue should reject a missing target with usage guidance");
    const auto invalid_ci_rescue_argument = dispatcher.Execute("ci rescue unknown");
    Check(!invalid_ci_rescue_argument.success &&
              invalid_ci_rescue_argument.error.find("ci rescue gitlab") != std::string::npos,
          "CI rescue should reject unsupported selectors before making a request");

    fs::create_directories("ci-rescue-fixture", error_code);
    {
        std::ofstream cmake_file("ci-rescue-fixture/CMakeLists.txt");
        cmake_file << "cmake_minimum_required(VERSION 3.16)\n"
                   << "project(CiRescueFixture NONE)\n"
                   << "add_custom_target(devops_app)\n"
                   << "enable_testing()\n";
    }
    {
        std::ofstream ci_file("ci-rescue-fixture/.gitlab-ci.yml");
        ci_file << "build_project:\n"
                << "  script:\n"
                << "    - cmake --build build --target devops_ap\n";
    }
    auto rescue_http = std::make_shared<FakeHttpClient>();
    rescue_http->get_responses = {
        {true, false, 200,
         R"json([{"id":501,"name":"build_project","stage":"build","status":"failed","ref":"feature/red","allow_failure":false,"pipeline":{"id":601},"web_url":"https://gitlab.example/jobs/501"}])json",
         ""},
        {true, false, 200,
         R"json({"id":501,"name":"build_project","status":"failed","ref":"feature/red","commit":{"id":"deadbeef"},"pipeline":{"id":601},"web_url":"https://gitlab.example/jobs/501"})json",
         ""},
        {true, false, 200,
         "ninja: error: unknown target 'devops_ap'\nERROR: Job failed: exit status 1\n", ""},
        {true, false, 200,
         R"json({"id":601,"status":"failed","web_url":"https://gitlab.example/pipelines/601"})json",
         ""},
    };
    SetTestEnvironment("GITLAB_API_URL", "https://gitlab.example/api/v4");
    SetTestEnvironment("GITLAB_PROJECT_ID", "group/project");
    SetTestEnvironment("GITLAB_TOKEN", "test-token");
    devops::tools::ToolDispatcher rescue_dispatcher(rescue_http);
    const auto rescue_cd = rescue_dispatcher.Execute("shell cd ci-rescue-fixture");
    Check(rescue_cd.success, "CI rescue integration fixture should become the shell workspace");
    const auto rescue_read_permission = rescue_dispatcher.Execute("ci rescue latest feature/red");
    Check(rescue_read_permission.need_permission && rescue_http->get_calls == 0 &&
              rescue_read_permission.permission_request.action == "gitlab_ci_read",
          "CI rescue should require GitLab read approval before making network requests");
    const auto rescue_apply_permission =
        rescue_dispatcher.Execute("ci rescue latest feature/red", true);
    Check(rescue_apply_permission.need_permission && rescue_http->get_calls == 4 &&
              rescue_apply_permission.permission_request.action == "ci_rescue_apply" &&
              rescue_apply_permission.permission_request.risk_level ==
                  devops::permission::RiskLevel::High &&
              rescue_apply_permission.proposed_diff.find("devops_ap") != std::string::npos &&
              rescue_apply_permission.proposed_diff.find("devops_app") != std::string::npos,
          "CI rescue should discover, diagnose, and show a repair diff before local execution");
    const auto completed_rescue = rescue_dispatcher.Execute("ci rescue latest feature/red", true);
    Check(completed_rescue.success && completed_rescue.has_tool_execution &&
              completed_rescue.tool_name == "CiRescueController" &&
              completed_rescue.output.find("[fixed]") != std::string::npos &&
              completed_rescue.output.find("Status: passed") != std::string::npos &&
              ReadTextFile("ci-rescue-fixture/.gitlab-ci.yml").find("devops_app") !=
                  std::string::npos,
          "approved CI rescue should apply the reviewed repair and pass local verification");
    const auto completed_rescue_diff = rescue_dispatcher.Execute("diff");
    Check(completed_rescue_diff.success &&
              completed_rescue_diff.output.find("devops_app") != std::string::npos,
          "CI rescue repairs should remain available through the normal diff command");

    fs::create_directories("ci-rescue-failure-fixture", error_code);
    {
        std::ofstream cmake_file("ci-rescue-failure-fixture/CMakeLists.txt");
        cmake_file << "cmake_minimum_required(VERSION 3.16)\n"
                   << "project(CiRescueFailureFixture NONE)\n"
                   << "add_custom_target(devops_app COMMAND ${CMAKE_COMMAND} -E false)\n"
                   << "enable_testing()\n";
    }
    {
        std::ofstream ci_file("ci-rescue-failure-fixture/.gitlab-ci.yml");
        ci_file << "build_project:\n"
                << "  script:\n"
                << "    - cmake --build build --target devops_ap\n";
    }
    auto failing_rescue_http = std::make_shared<FakeHttpClient>();
    failing_rescue_http->get_responses = rescue_http->get_responses;
    devops::tools::ToolDispatcher failing_rescue_dispatcher(failing_rescue_http);
    Check(failing_rescue_dispatcher.Execute("shell cd ci-rescue-failure-fixture").success,
          "failing CI rescue fixture should become the shell workspace");
    Check(failing_rescue_dispatcher.Execute("ci rescue latest feature/red").need_permission,
          "failing CI rescue should still require GitLab read approval");
    Check(failing_rescue_dispatcher.Execute("ci rescue latest feature/red", true).need_permission,
          "failing CI rescue should still require repair approval");
    const auto failed_rescue =
        failing_rescue_dispatcher.Execute("ci rescue latest feature/red", true);
    Check(!failed_rescue.success && failed_rescue.has_tool_execution &&
              failed_rescue.error.find("Status: failed") != std::string::npos,
          "CI rescue should fail the task when local verification fails");

    ClearTestEnvironment("GITLAB_API_URL");
    ClearTestEnvironment("GITLAB_PROJECT_ID");
    ClearTestEnvironment("GITLAB_TOKEN");
    fs::remove_all("ci-rescue-fixture", error_code);
    fs::remove_all("ci-rescue-failure-fixture", error_code);
    const auto missing_ci_log = dispatcher.Execute("ci diagnose missing-ci-job.log");
    Check(!missing_ci_log.success &&
              missing_ci_log.error.find("File does not exist") != std::string::npos,
          "ci diagnose should report an unreadable evidence file");
    fs::remove("ci-job.log", error_code);

    const auto fixture_server =
        fs::absolute(argc > 0 ? fs::path(argv[0]) : fs::path("devops_tests")).parent_path() /
        "mcp_test_server";
    const std::string quoted_fixture_command = "\"" + fixture_server.string() + "\"";
    {
        std::ofstream config("mcp-fixture-config.json");
        config << "{\"servers\":[{\"name\":\"fixture\",\"transport\":\"stdio\","
               << "\"command\":\"" << EscapeJson(quoted_fixture_command)
               << "\",\"enabled\":true}]}";
    }
    {
        devops::mcp::McpClient fixture_client("mcp-fixture-config.json");
        const auto tools = fixture_client.ListTools();
        Check(tools.size() == 1 && tools[0].name == "echo",
              "MCP client should discover tools from a stdio server");
        const auto call = fixture_client.CallTool("fixture.echo", "text=hello");
        Check(call.success && call.output.find("fixture: hello") != std::string::npos,
              "MCP client should call a discovered stdio tool");
    }
    {
        std::ofstream config("mcp-failing-config.json");
        config << "{\"servers\":[{\"name\":\"failing\",\"transport\":\"stdio\","
               << "\"command\":\"" << EscapeJson(quoted_fixture_command + " --fail")
               << "\",\"enabled\":true}]}";
    }
    {
        devops::mcp::McpClient failing_client("mcp-failing-config.json");
        Check(failing_client.ListTools().empty(),
              "MCP client should not report tools from a failed server");
        Check(failing_client.LastError().find("fixture startup failure") != std::string::npos,
              "MCP startup errors should include captured server stderr");
    }

    {
        std::ofstream config("mcp-known-tools-config.json");
        config
            << R"json({"servers":[{"name":"demo","transport":"mock","endpoint":"local://demo","enabled":true},{"name":"remote","transport":"streamable-http","endpoint":"https://mcp.example.test","enabled":true}]})json";
    }
    auto lazy_mcp_http = std::make_shared<FakeHttpClient>();
    {
        devops::mcp::McpClient lazy_mcp_client("mcp-known-tools-config.json", lazy_mcp_http);
        const auto known_tools = lazy_mcp_client.ListKnownTools();
        Check(known_tools.size() == 2 && known_tools[0].server_name == "demo",
              "known MCP tools should include the local demo without external discovery");
        Check(lazy_mcp_http->post_calls == 0,
              "known MCP tool lookup should not make hidden HTTP requests");
    }
    fs::remove("mcp-known-tools-config.json", error_code);

    const auto demo_mcp = dispatcher.Execute("mcp call demo.echo permission-check");
    Check(demo_mcp.success, "built-in read-only MCP demo tool should run without confirmation");
    const auto mcp_write_request =
        dispatcher.Execute("mcp call filesystem.write_file path=mcp-test.txt content=hello");
    Check(mcp_write_request.need_permission,
          "mutating MCP tools should require explicit permission");
    Check(mcp_write_request.permission_request.risk_level == devops::permission::RiskLevel::High,
          "mutating MCP tools should be classified as high risk");

    fs::remove_all("shell-cd-fixture", error_code);
    fs::create_directories("shell-cd-fixture", error_code);
    Check(!error_code, "shell cd fixture directory should be created");
    {
        std::ofstream marker("shell-cd-fixture/marker.txt");
        marker << "fixture";
    }

    const auto enter_fixture = dispatcher.Execute("shell cd shell-cd-fixture");
    Check(enter_fixture.success, "shell cd should update the session directory");

    const auto list_fixture = dispatcher.Execute("shell ls");
    Check(list_fixture.success, "shell ls should execute in the changed directory");
    Check(list_fixture.output.find("marker.txt") != std::string::npos,
          "shell ls should use the changed session directory");

    const auto return_to_root = dispatcher.Execute("shell cd ..");
    Check(return_to_root.success, "shell cd .. should restore the previous directory");
    fs::remove_all("shell-cd-fixture", error_code);

    devops::skills::SkillRegistry skill_registry;
    Check(std::string(devops::skills::kWebSearchSkillExecutorKey) == "builtin:web_search",
          "web search Skill interface should expose a stable executor key");
    const auto file_skill = skill_registry.Invoke("file_summary", "flow.txt");
    Check(file_skill.success, "file_summary skill should resolve");
    Check(file_skill.command == "read flow.txt",
          "file_summary skill should resolve through its executor");

    const auto shell_skill = skill_registry.Invoke("shell_command", "pwd");
    Check(shell_skill.success, "shell_command skill should resolve");
    Check(shell_skill.command == "shell pwd",
          "shell_command skill should resolve through its executor");

    const auto web_search_skill = skill_registry.Invoke("web_search", "CMake build");
    Check(web_search_skill.success, "web_search skill should resolve");
    Check(web_search_skill.command == "web search CMake build",
          "web_search skill should resolve through its executor");

    const auto missing_web_search_arguments = skill_registry.Invoke("web_search", "");
    Check(!missing_web_search_arguments.success,
          "web_search skill should reject missing arguments");
    Check(missing_web_search_arguments.error == "Usage: skill web_search <query>",
          "missing web_search arguments should return usage");

    const auto missing_skill_arguments = skill_registry.Invoke("file_summary", "");
    Check(!missing_skill_arguments.success, "skill should reject missing arguments");

    const auto empty_context = dispatcher.Execute("context");
    Check(empty_context.success, "empty context should be a successful command");
    Check(empty_context.output == "No context found.", "empty context should explain its state");

    const auto missing_arguments = skill_registry.Invoke("file_summary", "");

    Check(!missing_arguments.success, "file_summary should reject missing arguments");

    Check(missing_arguments.error == "Usage: skill file_summary <path>",
          "missing arguments should return usage");

    const auto unknown_skill = skill_registry.Invoke("unknown_skill", "test");

    Check(!unknown_skill.success, "unknown skill should fail");

    {
        std::ofstream legacy_context("data/context.txt");
        legacy_context << "User: legacy context should be ignored\n";
    }
    devops::context::ContextManager ignored_legacy_context;
    Check(ignored_legacy_context.GetContextPath() == "data/context.json",
          "default context persistence should use data/context.json");
    Check(ignored_legacy_context.GetMessages().empty(),
          "legacy context.txt content should not be migrated automatically");
    fs::remove("data/context.txt", error_code);

    devops::context::ContextManager context_manager("data/context-test.json");
    Check(context_manager.GetMessages().empty(), "missing context file should load as empty");
    Check(context_manager.AddUserInput("read README.md", "task-1"),
          "context should report a successful user message save");
    Check(context_manager.AddAgentOutput("FileReadTool read: README.md", "task-1", "tool_result"),
          "context should report a successful agent message save");
    Check(context_manager.AddUserInput("shell pwd", "task-2"),
          "context should save a second user message");
    Check(context_manager.AddAgentOutput("C:/Users/chuib/Desktop/gittest/DevOps", "task-2", "text"),
          "context should save a second agent message");
    Check(!fs::exists("data/context-test.json.tmp"),
          "successful context saves should not leave a temporary file");

    const auto context_document = nlohmann::json::parse(ReadTextFile("data/context-test.json"));
    Check(context_document.value("version", 0) == 1,
          "context JSON should include schema version 1");
    Check(context_document.value("conversation_id", std::string()) == "default",
          "context JSON should include the default conversation id");
    Check(!context_document.value("workspace", std::string()).empty(),
          "context JSON should include the workspace path");
    Check(context_document.contains("messages") && context_document["messages"].is_array(),
          "context JSON should include a messages array");
    Check(context_document["messages"].size() == 4,
          "context JSON should persist every structured message");
    Check(context_document["messages"][0].value("id", std::string()) == "message-1",
          "context messages should receive stable sequential ids");
    Check(context_document["messages"][0].value("task_id", std::string()) == "task-1",
          "context messages should record the owning task id");
    Check(context_document["messages"][0].value("role", std::string()) == "user",
          "user input should use the user role");
    Check(context_document["messages"][0].value("type", std::string()) == "text",
          "user input should use the text message type");
    Check(context_document["messages"][1].value("role", std::string()) == "assistant",
          "agent output should use the assistant role");
    Check(context_document["messages"][1].value("type", std::string()) == "tool_result",
          "tool output should keep its structured message type");
    Check(!context_document["messages"][0].value("timestamp", std::string()).empty(),
          "context messages should include a timestamp");

    devops::context::ContextManager loaded_context("data/context-test.json");
    const auto loaded_messages = loaded_context.GetMessages();
    Check(loaded_messages.size() == 4, "context should reload multiple saved messages");
    Check(loaded_messages[0].content == "read README.md",
          "reloaded context should include user message");
    Check(loaded_messages[0].task_id == "task-1",
          "reloaded context should preserve the first task id");
    Check(loaded_messages[1].content == "FileReadTool read: README.md",
          "reloaded context should include agent message");
    Check(loaded_messages[1].type == "tool_result",
          "reloaded context should preserve the tool result type");
    Check(loaded_messages[2].content == "shell pwd",
          "reloaded context should include second user message");
    Check(loaded_messages[3].content == "C:/Users/chuib/Desktop/gittest/DevOps",
          "reloaded context should include second agent message");
    Check(loaded_context.Clear(), "context clear should succeed");
    Check(devops::context::ContextManager("data/context-test.json").GetMessages().empty(),
          "cleared context should reload as empty");
    const auto cleared_context_document =
        nlohmann::json::parse(ReadTextFile("data/context-test.json"));
    Check(cleared_context_document["messages"].empty(),
          "context clear should persist an empty messages array");

    {
        std::ofstream corrupt_context("data/context-test-corrupt.json");
        corrupt_context << "{ this is not valid JSON";
    }
    const std::string corrupt_context_content = ReadTextFile("data/context-test-corrupt.json");
    devops::context::ContextManager corrupt_context("data/context-test-corrupt.json");
    Check(corrupt_context.GetMessages().empty(), "corrupt context should fall back to empty");
    Check(!corrupt_context.GetLastError().empty(), "corrupt context should report an error");
    Check(ReadTextFile("data/context-test-corrupt.json") == corrupt_context_content,
          "loading corrupt context should preserve the original file");

    devops::context::ContextLimits task_limits;
    task_limits.max_tasks = 2;
    task_limits.max_content_bytes = 1000;
    devops::context::ContextManager limited_context("data/context-limited.json", task_limits);
    Check(limited_context.GetMessages().empty(),
          "custom context limits should keep a missing context empty");
    Check(limited_context.AddUserInput("task one input", "task-1"),
          "limited context should save the first task input");
    Check(limited_context.AddAgentOutput("task one output", "task-1"),
          "limited context should save the first task output");
    Check(limited_context.AddUserInput("task two input", "task-2"),
          "limited context should save the second task input");
    Check(limited_context.AddAgentOutput("task two output", "task-2"),
          "limited context should save the second task output");
    Check(limited_context.AddUserInput("task three input", "task-3"),
          "limited context should save the third task input");
    Check(limited_context.AddAgentOutput("task three output", "task-3"),
          "limited context should save the third task output");

    const auto& task_limited_messages = limited_context.GetMessages();
    Check(task_limited_messages.size() == 4,
          "task limit should retain two complete user and assistant pairs");
    Check(task_limited_messages[0].task_id == "task-2" &&
              task_limited_messages[1].task_id == "task-2",
          "task limit should remove every message from the oldest task");
    Check(task_limited_messages[2].task_id == "task-3" &&
              task_limited_messages[3].task_id == "task-3",
          "task limit should retain the newest complete task");

    devops::context::ContextLimits byte_limits;
    byte_limits.max_tasks = 10;
    byte_limits.max_content_bytes = 20;
    devops::context::ContextManager byte_limited_context("data/context-byte-limited.json",
                                                         byte_limits);
    Check(byte_limited_context.AddUserInput("1234567890", "task-1"),
          "byte limited context should save the first task");
    Check(byte_limited_context.AddUserInput("abcdefghijk", "task-2"),
          "byte limited context should save the second task");
    Check(byte_limited_context.GetMessages().size() == 1 &&
              byte_limited_context.GetMessages()[0].task_id == "task-2",
          "byte limit should remove the oldest complete task");

    devops::context::ContextLimits oversized_limits;
    oversized_limits.max_tasks = 0;
    oversized_limits.max_content_bytes = 5;
    devops::context::ContextManager oversized_context("data/context-oversized.json",
                                                      oversized_limits);
    Check(oversized_context.AddUserInput("latest oversized input", "task-latest"),
          "oversized latest task input should still be saved");
    Check(oversized_context.AddAgentOutput("latest oversized output", "task-latest"),
          "oversized latest task output should still be saved");
    Check(oversized_context.GetMessages().size() == 2,
          "all messages from the latest oversized task should remain complete");

    devops::context::ContextLimits empty_task_limits;
    empty_task_limits.max_tasks = 2;
    empty_task_limits.max_content_bytes = 1000;
    devops::context::ContextManager empty_task_context("data/context-empty-task.json",
                                                       empty_task_limits);
    Check(empty_task_context.AddUserInput("first message without task id"),
          "context should save the first message without a task id");
    Check(empty_task_context.AddAgentOutput("second message without task id"),
          "context should save the second message without a task id");
    Check(empty_task_context.AddUserInput("third message without task id"),
          "context should save the third message without a task id");
    Check(empty_task_context.GetMessages().size() == 2 &&
              empty_task_context.GetMessages()[0].id == "message-2",
          "messages without task ids should use independent retention groups");

    {
        nlohmann::json loaded_limit_document;
        loaded_limit_document["version"] = 1;
        loaded_limit_document["conversation_id"] = "default";
        loaded_limit_document["workspace"] = ".";
        loaded_limit_document["messages"] = nlohmann::json::array({
            {{"id", "message-1"},
             {"task_id", "task-1"},
             {"role", "user"},
             {"type", "text"},
             {"content", "oldest"},
             {"timestamp", "2026-07-13T10:00:00"}},
            {{"id", "message-2"},
             {"task_id", "task-2"},
             {"role", "user"},
             {"type", "text"},
             {"content", "middle"},
             {"timestamp", "2026-07-13T10:01:00"}},
            {{"id", "message-3"},
             {"task_id", "task-3"},
             {"role", "user"},
             {"type", "text"},
             {"content", "newest"},
             {"timestamp", "2026-07-13T10:02:00"}},
        });
        std::ofstream loaded_limit_file("data/context-load-limited.json");
        loaded_limit_file << loaded_limit_document.dump(2) << '\n';
    }

    devops::context::ContextManager load_limited_context("data/context-load-limited.json",
                                                         task_limits);
    Check(load_limited_context.GetLastError().empty(),
          "loading and persisting trimmed context should succeed");
    Check(load_limited_context.GetMessages().size() == 2,
          "loading oversized context should apply task limits");
    Check(load_limited_context.GetMessages()[0].task_id == "task-2",
          "loading oversized context should remove the oldest task");

    const auto persisted_limited_document =
        nlohmann::json::parse(ReadTextFile("data/context-load-limited.json"));
    Check(persisted_limited_document["messages"].size() == 2,
          "loading oversized context should safely persist the trimmed messages");
    Check(!fs::exists("data/context-load-limited.json.tmp"),
          "loading and trimming context should not leave a temporary file");
    Check(load_limited_context.AddUserInput("next", "task-4"),
          "trimmed loaded context should accept a new message");
    Check(load_limited_context.GetMessages().back().id == "message-4",
          "trimmed loaded context should continue the historical message id sequence");

    fs::create_directory("data/context-save-failure.json", error_code);
    devops::context::ContextManager failed_context("data/context-save-failure.json");
    Check(!failed_context.AddUserInput("message that cannot be saved", "task-failure"),
          "context should report a failed user message save");
    Check(!failed_context.GetLastError().empty(),
          "failed context save should expose an error message");
    Check(!fs::exists("data/context-save-failure.json.tmp"),
          "failed context save should clean up its temporary file");
    fs::remove_all("data/context-save-failure.json", error_code);

    fs::remove("data/context.json", error_code);
    fs::create_directory("data/context.json", error_code);
    devops::agent::Agent context_warning_agent;
    auto context_warning_task = context_warning_agent.CreateTask("help");
    context_warning_task = context_warning_agent.RunTask(context_warning_task);
    const int context_warning_count = static_cast<int>(std::count_if(
        context_warning_task.steps.begin(), context_warning_task.steps.end(),
        [](const std::string& step) { return step.rfind("Context warning: ", 0) == 0; }));
    Check(context_warning_task.status == TaskStatus::Done,
          "context save failure should not fail a successful task");
    Check(context_warning_count == 2,
          "agent should record user and agent context save failures as warnings");
    fs::remove_all("data/context.json", error_code);
    fs::remove("data/history.json", error_code);

    const auto empty_history = dispatcher.Execute("history");
    Check(empty_history.success, "empty history should be a successful command");
    Check(empty_history.output == "No history found.", "empty history should explain its state");

    const auto write = dispatcher.Execute("write flow.txt hello world");
    Check(write.success, "write should create a new file");

    const auto multiline_write =
        dispatcher.Execute("write multiline-flow.txt first line\nsecond line");
    Check(
        multiline_write.success && ReadTextFile("multiline-flow.txt") == "first line\nsecond line",
        "write should preserve multiline content");
    fs::remove("multiline-flow.txt", error_code);

    const auto read_before = dispatcher.Execute("read flow.txt");
    Check(read_before.success, "read should open the created file");
    Check(read_before.output.find("hello world") != std::string::npos,
          "read should return file content");

    const auto edit_request = dispatcher.Execute("edit flow.txt hello => goodbye");
    Check(edit_request.need_permission, "editing an existing file should require permission");
    Check(edit_request.permission_request.risk_level == devops::permission::RiskLevel::High,
          "file editing should be high risk");

    const auto edit = dispatcher.Execute("edit flow.txt hello => goodbye", true);
    Check(edit.success, "approved edit should replace text");

    const auto read_after = dispatcher.Execute("read flow.txt");
    Check(read_after.output.find("goodbye world") != std::string::npos,
          "edited content should be readable");

    devops::permission::PermissionManager permission_manager;
    const auto dangerous_shell = permission_manager.EvaluateRisk("shell_exec", "rm -rf temp");
    Check(dangerous_shell.risk_level == devops::permission::RiskLevel::High,
          "dangerous shell command should be high risk");
    Check(!permission_manager.IsAutoApproved(dangerous_shell),
          "high-risk shell command should not be auto-approved");
    const auto normal_shell = permission_manager.EvaluateRisk("shell_exec", "echo hello");
    Check(normal_shell.risk_level == devops::permission::RiskLevel::Medium,
          "normal shell command should remain medium risk");
    Check(permission_manager.IsAutoApproved(normal_shell),
          "medium-risk shell command should stay auto-approved");
    const auto windows_path =
        permission_manager.EvaluateRisk("file_write", "C:/Windows/System32/demo.txt");
    Check(windows_path.risk_level == devops::permission::RiskLevel::High,
          "Windows protected paths should be high risk");
    const auto macos_path = permission_manager.EvaluateRisk("file_write", "/System/demo.txt");
    Check(macos_path.risk_level == devops::permission::RiskLevel::High,
          "macOS protected paths should be high risk");
    const auto shell_sensitive_path =
        permission_manager.EvaluateRisk("shell_exec", "type C:/Windows/System32/drivers/etc/hosts");
    Check(shell_sensitive_path.risk_level == devops::permission::RiskLevel::High,
          "shell commands mentioning protected paths should be high risk");

    {
        std::ofstream config("permission-test-rules.json");
        config << "{\n"
               << "  \"dangerous_commands\": [\"erase-me\"],\n"
               << "  \"protected_paths\": [\"/custom-secret\"],\n"
               << "  \"require_confirmation_for\": [\"execute_shell\"]\n"
               << "}\n";
    }
    devops::permission::PermissionManager configured_manager("permission-test-rules.json");
    const auto configured_shell =
        configured_manager.EvaluateRisk("shell_exec", "erase-me workspace");
    Check(configured_shell.risk_level == devops::permission::RiskLevel::High,
          "custom dangerous command from permissions.json should be high risk");
    const auto configured_path =
        configured_manager.EvaluateRisk("file_read", "/custom-secret/token.txt");
    Check(configured_path.risk_level == devops::permission::RiskLevel::Medium,
          "custom protected path from permissions.json should be medium risk for reads");

    devops::storage::Storage storage;
    Task stored_task;
    stored_task.id = "task-42";
    stored_task.input = "read flow.txt";
    stored_task.status = TaskStatus::Done;
    stored_task.result = "stored result";
    stored_task.steps = {"Task created", "Running task"};
    Check(storage.SaveTask(stored_task), "history should save a task");

    const auto history = dispatcher.Execute("history");
    Check(history.success, "history should list saved tasks");
    Check(history.output.find("task-42") != std::string::npos,
          "history list should include task id");
    Check(history.output.find("status=done") != std::string::npos,
          "history list should include task status");
    Check(history.output.find("input=read flow.txt") != std::string::npos,
          "history list should include task input");

    const auto history_detail = dispatcher.Execute("history task-42");
    Check(history_detail.success, "history detail should load a single task");
    Check(history_detail.output.find("=== Task: task-42 ===") != std::string::npos,
          "history detail should show a task header");
    Check(history_detail.output.find("stored result") != std::string::npos,
          "history detail should include the stored result");

    devops::storage::ReplayService replay_service;
    const auto replay = replay_service.ReplayTask("task-42");
    Check(replay.success, "replay should find a saved task");
    Check(replay.output.find("stored result") != std::string::npos,
          "replay should include the saved result");
    Check(replay.output.find("View-only replay") != std::string::npos,
          "replay should be labeled as view-only");

    const auto rerun = dispatcher.Execute("rerun task-42");
    Check(rerun.success, "rerun should execute the original task input");
    Check(rerun.output.find("Re-run task-42") != std::string::npos,
          "rerun output should identify the source task");
    Check(rerun.output.find("FileReadTool read: flow.txt") != std::string::npos,
          "rerun should include fresh execution output");

    const auto clear_history = dispatcher.Execute("history clear");
    Check(clear_history.success, "history clear should succeed");
    Check(dispatcher.Execute("history").output == "No history found.",
          "history should be empty after clearing");

    devops::agent::Agent logging_agent;
    auto logged_task = logging_agent.CreateTask("read flow.txt");
    logged_task = logging_agent.RunTask(logged_task);
    const auto execution_log = ReadTextFile("logs/execution.log");
    Check(execution_log.find("\"type\":\"tool_execution\"") != std::string::npos,
          "execution log should record tool execution events");
    Check(execution_log.find("tool=FileReadTool") != std::string::npos,
          "execution log should record tool name");
    Check(execution_log.find("params=path=flow.txt") != std::string::npos,
          "execution log should record tool parameters");
    Check(execution_log.find("duration_ms=") != std::string::npos,
          "execution log should record execution duration");

    const auto agent_context_messages =
        devops::context::ContextManager("data/context.json").GetMessages();
    Check(agent_context_messages.size() == 2,
          "agent execution should persist one user and one assistant message");
    Check(agent_context_messages[0].task_id == logged_task.id,
          "agent user context should reference the current task");
    Check(agent_context_messages[1].task_id == logged_task.id,
          "agent output context should reference the current task");
    Check(agent_context_messages[1].type == "tool_result",
          "successful tool execution should persist as a tool result message");

    const auto saved_context = dispatcher.Execute("context");
    Check(saved_context.success, "context should show saved conversation");
    Check(saved_context.output.find("User: read flow.txt") != std::string::npos,
          "context should include user task input");
    Check(saved_context.output.find("Agent: FileReadTool read: flow.txt") != std::string::npos,
          "context should include agent task output");

    const auto clear_context = dispatcher.Execute("context clear");
    Check(clear_context.success, "context clear should succeed");
    Check(clear_context.output == "Context cleared.", "context clear should explain its result");
    Check(dispatcher.Execute("context").output == "No context found.",
          "context should be empty after clearing");

    devops::agent::Agent context_agent;
    auto first_context_task = context_agent.CreateTask("unknown-before-clear");
    first_context_task = context_agent.RunTask(first_context_task);
    auto clear_context_task = context_agent.CreateTask("context clear");
    clear_context_task = context_agent.RunTask(clear_context_task);
    Check(clear_context_task.status == TaskStatus::Done,
          "agent context clear should complete successfully");
    auto second_context_task = context_agent.CreateTask("read flow.txt");
    second_context_task = context_agent.RunTask(second_context_task);
    auto show_context_task = context_agent.CreateTask("context");
    show_context_task = context_agent.RunTask(show_context_task);
    Check(show_context_task.result.find("User: read flow.txt") != std::string::npos,
          "context after clear should include the new read command");
    Check(show_context_task.result.find("unknown-before-clear") == std::string::npos,
          "context after clear should not include messages from before clear");
    Check(show_context_task.result.find("=== Context (2 messages) ===") != std::string::npos,
          "context after clear should not restore messages from before clear");

    auto mock_search_provider = std::make_shared<devops::tools::MockWebSearchProvider>();

    devops::tools::WebSearchTool web_search_tool(mock_search_provider);

    const auto empty_web_search = web_search_tool.Search("");
    Check(!empty_web_search.success, "web search should reject an empty query");
    Check(!empty_web_search.error.empty(), "empty web search should return an error");

    const auto zero_result_limit = web_search_tool.Search("CMake", 0);
    Check(!zero_result_limit.success, "web search should reject a zero result limit");

    const auto cmake_search = web_search_tool.Search("CMake build", 3);
    Check(cmake_search.success, "mock web search should succeed");
    Check(!cmake_search.results.empty(), "CMake search should return a result");
    Check(cmake_search.results.size() <= 3, "web search should respect max_results");
    Check(cmake_search.results[0].title.find("CMake") != std::string::npos,
          "CMake result should be ranked first");

    const auto no_match_search = web_search_tool.Search("rust cargo ownership");
    Check(no_match_search.success, "a web search with no matches should still succeed");
    Check(no_match_search.results.empty(), "a web search with no matches should be empty");

    auto fake_http_client = std::make_shared<FakeHttpClient>();
    fake_http_client->response.transport_success = true;
    fake_http_client->response.status_code = 200;
    fake_http_client->response.body = R"json({
        "output": {
            "choices": [
                {
                    "message": {
                        "role": "assistant",
                        "content": "Search completed."
                    },
                    "finish_reason": "stop"
                }
            ],
            "search_info": {
                "search_results": [
                    {
                        "index": 1,
                        "title": "CMake Documentation",
                        "url": "https://cmake.org/cmake/help/latest/",
                        "site_name": "CMake"
                    }
                ]
            }
        }
    })json";

    auto bailian_search_provider = std::make_shared<devops::tools::BailianWebSearchProvider>(
        "dashscope-test-key", fake_http_client, "https://dashscope.test/generation", "qwen-plus");
    devops::tools::WebSearchTool bailian_search_tool(bailian_search_provider);

    const auto bailian_search = bailian_search_tool.Search("CMake build", 3);
    Check(bailian_search.success, "Bailian web search response should be parsed");
    Check(bailian_search.provider == "bailian", "Bailian web search should identify its provider");
    Check(bailian_search.results.size() == 1, "Bailian web search should return parsed sources");
    Check(bailian_search.results[0].url == "https://cmake.org/cmake/help/latest/",
          "Bailian web search should parse source URLs");
    Check(fake_http_client->last_url == "https://dashscope.test/generation",
          "Bailian web search should use the configured endpoint");
    Check(fake_http_client->last_body.find("\"enable_search\":true") != std::string::npos,
          "Bailian web search should enable online search");
    Check(fake_http_client->last_body.find("\"forced_search\":true") != std::string::npos,
          "Bailian web search should force online search");

    bool bailian_token_header_found = false;
    for (const auto& header : fake_http_client->last_headers) {
        if (header == "Authorization: Bearer dashscope-test-key") {
            bailian_token_header_found = true;
            break;
        }
    }
    Check(bailian_token_header_found, "Bailian web search should send the API key");

    auto retrying_http_client = std::make_shared<FakeHttpClient>();
    devops::tools::HttpResponse timeout_response;
    timeout_response.retryable = true;
    timeout_response.error = "HTTP request failed: Timeout was reached";
    retrying_http_client->post_responses = {timeout_response, fake_http_client->response};
    auto retrying_search_provider = std::make_shared<devops::tools::BailianWebSearchProvider>(
        "dashscope-test-key", retrying_http_client, "https://dashscope.test/generation",
        "qwen-plus", 2);
    const auto retrying_search = retrying_search_provider->Search("C++17 tutorial", 3);
    Check(retrying_search.success, "Bailian web search should recover from a transient timeout");
    Check(retrying_http_client->post_calls == 2,
          "Bailian web search should retry a transient timeout once");

    const auto missing_web_query = dispatcher.Execute("web search");
    Check(!missing_web_query.success, "web search command should reject a missing query");
    Check(missing_web_query.error == devops::tools::kWebSearchUsage,
          "missing web search query should return usage");

    const auto web_command = dispatcher.Execute("web search CMake build");
    Check(web_command.success, "web search command should succeed");
    Check(web_command.output.find("Provider: mock") != std::string::npos,
          "web search output should identify mock provider");
    Check(web_command.output.find("CMake") != std::string::npos,
          "web search command should include CMake result");

    const auto web_search_skill_command = dispatcher.Execute("skill web_search CMake build");
    Check(web_search_skill_command.success, "web_search skill command should succeed");
    Check(web_search_skill_command.output.find("Provider: mock") != std::string::npos,
          "web_search skill output should identify mock provider");
    Check(web_search_skill_command.output.find("Query: CMake build") != std::string::npos,
          "web_search skill output should include the query");

    const auto no_match_web_command = dispatcher.Execute("web search rust cargo ownership");
    Check(no_match_web_command.success, "web search command with no matches should succeed");
    Check(no_match_web_command.output.find("No matching results.") != std::string::npos,
          "web search command should explain when no results match");

    auto deepseek_http_client = std::make_shared<FakeHttpClient>();
    deepseek_http_client->response.transport_success = true;
    deepseek_http_client->response.status_code = 200;
    deepseek_http_client->response.body = R"json({
        "model": "deepseek-chat",
        "choices": [{
            "message": {"role": "assistant", "content": "Use CMake to configure the project."},
            "finish_reason": "stop"
        }],
        "usage": {"prompt_tokens": 11, "completion_tokens": 8, "total_tokens": 19}
    })json";
    devops::llm::DeepSeekConfig deepseek_config;
    deepseek_config.api_key = "deepseek-test-key";
    deepseek_config.endpoint = "https://deepseek.test/chat/completions";
    deepseek_config.model = "deepseek-chat";
    devops::llm::DeepSeekClient deepseek_client(deepseek_config, deepseek_http_client);

    devops::llm::LlmRequest llm_request;
    llm_request.messages.push_back(
        {devops::llm::LlmRole::System, "You are a coding assistant.", "", ""});
    llm_request.messages.push_back(
        {devops::llm::LlmRole::User, "How do I build this project?", "", ""});
    llm_request.tools.push_back(
        {"read_file", "Read a local file.",
         R"json({"type":"object","properties":{"path":{"type":"string"}},"required":["path"]})json"});
    const auto deepseek_response = deepseek_client.Complete(llm_request);
    Check(deepseek_response.success, "DeepSeek client should parse a successful completion");
    Check(deepseek_response.content.find("CMake") != std::string::npos,
          "DeepSeek client should return assistant content");
    Check(deepseek_response.total_tokens == 19, "DeepSeek client should return usage information");
    Check(deepseek_http_client->last_url == "https://deepseek.test/chat/completions",
          "DeepSeek client should use the configured endpoint");
    Check(deepseek_http_client->last_body.find("\"tool_choice\":\"auto\"") != std::string::npos,
          "DeepSeek client should advertise supplied tools");

    deepseek_http_client->response.body = R"json({
        "model": "deepseek-chat",
        "choices": [{
            "message": {
                "role": "assistant",
                "content": null,
                "tool_calls": [{
                    "id": "call-read-1",
                    "type": "function",
                    "function": {"name": "read_file", "arguments": "{\"path\":\"README.md\"}"}
                }]
            },
            "finish_reason": "tool_calls"
        }]
    })json";
    const auto tool_call_response = deepseek_client.Complete(llm_request);
    Check(tool_call_response.success && tool_call_response.tool_calls.size() == 1,
          "DeepSeek client should parse a tool call response");
    Check(tool_call_response.tool_calls[0].name == "read_file",
          "DeepSeek client should preserve the requested tool name");

    devops::llm::LlmRequest tool_result_request = llm_request;
    tool_result_request.messages.push_back(
        {devops::llm::LlmRole::Assistant, "", "", "", tool_call_response.tool_calls});
    tool_result_request.messages.push_back(
        {devops::llm::LlmRole::Tool, "README content", "read_file", "call-read-1"});
    deepseek_http_client->response.body = R"json({
        "model": "deepseek-chat",
        "choices": [{
            "message": {"role": "assistant", "content": "I read the file."},
            "finish_reason": "stop"
        }]
    })json";
    const auto tool_result_response = deepseek_client.Complete(tool_result_request);
    Check(tool_result_response.success,
          "DeepSeek client should send assistant tool calls and tool results");
    Check(deepseek_http_client->last_body.find("\"tool_calls\"") != std::string::npos,
          "DeepSeek requests should include assistant tool calls");
    Check(deepseek_http_client->last_body.find("\"tool_call_id\":\"call-read-1\"") !=
              std::string::npos,
          "DeepSeek requests should include the matching tool call id");

    devops::llm::LlmRequest invalid_utf8_request = llm_request;
    invalid_utf8_request.messages.push_back({devops::llm::LlmRole::Tool,
                                             std::string("shell output: \xFD"), "shell_command",
                                             "call-bad-utf8"});
    const auto invalid_utf8_response = deepseek_client.Complete(invalid_utf8_request);
    Check(!invalid_utf8_response.success,
          "DeepSeek client should reject invalid UTF-8 instead of throwing");
    Check(invalid_utf8_response.error.find("invalid UTF-8") != std::string::npos,
          "DeepSeek client should explain invalid request text");
    auto retrying_deepseek_http_client = std::make_shared<FakeHttpClient>();
    devops::tools::HttpResponse deepseek_timeout_response;
    deepseek_timeout_response.retryable = true;
    deepseek_timeout_response.error = "HTTP request failed: Timeout was reached";
    retrying_deepseek_http_client->post_responses = {deepseek_timeout_response,
                                                     deepseek_http_client->response};
    devops::llm::DeepSeekConfig retrying_deepseek_config = deepseek_config;
    retrying_deepseek_config.retry_count = 1;
    devops::llm::DeepSeekClient retrying_deepseek_client(retrying_deepseek_config,
                                                         retrying_deepseek_http_client);
    const auto retrying_deepseek_response = retrying_deepseek_client.Complete(llm_request);
    Check(retrying_deepseek_response.success,
          "DeepSeek client should recover from a transient timeout");
    Check(retrying_deepseek_http_client->post_calls == 2,
          "DeepSeek client should retry a transient timeout once");

    auto fake_agent_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse read_request_response;
    read_request_response.success = true;
    read_request_response.tool_calls.push_back(
        {"call-agent-read", "read_file", R"json({"path":"flow.txt"})json"});
    devops::llm::LlmResponse final_agent_response;
    final_agent_response.success = true;
    final_agent_response.content = "The file contains goodbye world.";
    fake_agent_llm->responses = {read_request_response, final_agent_response};

    devops::agent::Agent ai_agent(fake_agent_llm);
    auto ai_task = ai_agent.CreateTask("Read flow.txt and summarize it.");
    ai_task = ai_agent.RunTask(ai_task);
    Check(ai_task.status == TaskStatus::Done,
          "AI agent should finish after the model returns a final answer");
    Check(ai_task.result == "The file contains goodbye world.",
          "AI agent should return the model final answer");
    Check(fake_agent_llm->requests.size() == 2,
          "AI agent should call the model again after executing a tool");
    if (!fake_agent_llm->requests.empty()) {
        const auto has_read_file = std::any_of(
            fake_agent_llm->requests.front().tools.begin(),
            fake_agent_llm->requests.front().tools.end(),
            [](const devops::llm::LlmToolDefinition& tool) { return tool.name == "read_file"; });
        const auto has_write_file = std::any_of(
            fake_agent_llm->requests.front().tools.begin(),
            fake_agent_llm->requests.front().tools.end(),
            [](const devops::llm::LlmToolDefinition& tool) { return tool.name == "write_file"; });
        Check(has_read_file && has_write_file,
              "AI agent should provide file tool schemas to the model");
        const auto supports_general_questions =
            std::any_of(fake_agent_llm->requests.front().messages.begin(),
                        fake_agent_llm->requests.front().messages.end(),
                        [](const devops::llm::LlmMessage& message) {
                            return message.role == devops::llm::LlmRole::System &&
                                   message.content.find("general questions") != std::string::npos &&
                                   message.content.find("weather") != std::string::npos;
                        });
        Check(supports_general_questions,
              "AI agent should explicitly support general and current-information questions");
    }
    if (fake_agent_llm->requests.size() == 2) {
        Check(fake_agent_llm->requests[1].messages.back().role == devops::llm::LlmRole::Tool,
              "AI agent should return the tool result to the model");
        Check(fake_agent_llm->requests[1].messages.back().tool_call_id == "call-agent-read",
              "AI agent should preserve the tool call id when returning a result");
    }

    auto mcp_agent_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse mcp_tool_response;
    mcp_tool_response.success = true;
    mcp_tool_response.tool_calls.push_back(
        {"call-agent-mcp", "mcp__demo__project_info", R"json({})json"});
    devops::llm::LlmResponse mcp_final_response;
    mcp_final_response.success = true;
    mcp_final_response.content = "The project information was read through MCP.";
    mcp_agent_llm->responses = {mcp_tool_response, mcp_final_response};

    devops::agent::Agent mcp_agent(mcp_agent_llm);
    auto mcp_agent_task = mcp_agent.CreateTask("Use MCP to inspect this project.");
    mcp_agent_task = mcp_agent.RunTask(mcp_agent_task);
    Check(mcp_agent_task.status == TaskStatus::Done && mcp_agent_llm->requests.size() == 2,
          "AI agent should execute a local MCP tool and return to the model");
    if (!mcp_agent_llm->requests.empty()) {
        const auto has_demo_project_info =
            std::any_of(mcp_agent_llm->requests.front().tools.begin(),
                        mcp_agent_llm->requests.front().tools.end(),
                        [](const devops::llm::LlmToolDefinition& tool) {
                            return tool.name == "mcp__demo__project_info";
                        });
        Check(has_demo_project_info,
              "AI agent should expose demo MCP tools without duplicating the server name");
    }
    if (mcp_agent_llm->requests.size() == 2) {
        const auto has_mcp_result = std::any_of(
            mcp_agent_llm->requests[1].messages.begin(), mcp_agent_llm->requests[1].messages.end(),
            [](const devops::llm::LlmMessage& message) {
                return message.role == devops::llm::LlmRole::Tool &&
                       message.content.find("MCP server: demo") != std::string::npos;
            });
        Check(has_mcp_result, "AI agent should execute the correctly qualified demo MCP tool name");
    }

    auto long_running_agent_llm = std::make_shared<FakeLlmClient>();
    for (int round = 1; round <= 9; ++round) {
        devops::llm::LlmResponse tool_response;
        tool_response.success = true;
        tool_response.tool_calls.push_back({"call-long-read-" + std::to_string(round), "read_file",
                                            R"json({"path":"flow.txt"})json"});
        long_running_agent_llm->responses.push_back(tool_response);
    }
    devops::llm::LlmResponse long_running_final_response;
    long_running_final_response.success = true;
    long_running_final_response.content = "Finished after all requested inspections.";
    long_running_agent_llm->responses.push_back(long_running_final_response);

    devops::agent::Agent long_running_agent(long_running_agent_llm);
    auto long_running_task =
        long_running_agent.CreateTask("Inspect flow.txt thoroughly and report the result.");
    long_running_task = long_running_agent.RunTask(long_running_task);
    Check(long_running_task.status == TaskStatus::Done &&
              long_running_task.result == "Finished after all requested inspections.",
          "AI tasks should not fail at the old eight-round boundary");
    Check(long_running_agent_llm->requests.size() == 10,
          "AI agent should continue beyond eight model/tool rounds when progress is being made");

    auto successful_search_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse successful_search_tool_response;
    successful_search_tool_response.success = true;
    successful_search_tool_response.tool_calls.push_back(
        {"call-search-success", "web_search", R"json({"query":"CMake build"})json"});
    devops::llm::LlmResponse successful_search_final_response;
    successful_search_final_response.success = true;
    successful_search_final_response.content = "Here is the current CMake information.";
    successful_search_llm->responses = {successful_search_tool_response,
                                        successful_search_final_response};

    devops::agent::Agent successful_search_agent(successful_search_llm);
    auto successful_search_task =
        successful_search_agent.CreateTask("Find current CMake build information.");
    successful_search_task = successful_search_agent.RunTask(successful_search_task);
    Check(successful_search_task.status == TaskStatus::Done,
          "AI agent should answer after a successful web search");
    if (successful_search_llm->requests.size() == 2) {
        const auto& follow_up = successful_search_llm->requests[1];
        const bool still_has_web_search = std::any_of(
            follow_up.tools.begin(), follow_up.tools.end(),
            [](const devops::llm::LlmToolDefinition& tool) { return tool.name == "web_search"; });
        Check(!still_has_web_search,
              "successful web search should be closed before requesting the final answer");
        Check(follow_up.messages.back().content.find("Answer the user's question now") !=
                  std::string::npos,
              "successful web search should tell the model to synthesize instead of searching "
              "again");
    }

    auto stubborn_search_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse stubborn_search_start = successful_search_tool_response;
    devops::llm::LlmResponse stubborn_search_repeat_one;
    stubborn_search_repeat_one.success = true;
    stubborn_search_repeat_one.tool_calls.push_back(
        {"call-search-repeat-1", "web_search", R"json({"query":"CMake latest"})json"});
    devops::llm::LlmResponse stubborn_search_repeat_two;
    stubborn_search_repeat_two.success = true;
    stubborn_search_repeat_two.tool_calls.push_back(
        {"call-search-repeat-2", "web_search", R"json({"query":"CMake current"})json"});
    stubborn_search_llm->responses = {stubborn_search_start, stubborn_search_repeat_one,
                                      stubborn_search_repeat_two};

    devops::agent::Agent stubborn_search_agent(stubborn_search_llm);
    auto stubborn_search_task = stubborn_search_agent.CreateTask("Find current CMake information.");
    stubborn_search_task = stubborn_search_agent.RunTask(stubborn_search_task);
    Check(stubborn_search_task.status == TaskStatus::Done &&
              stubborn_search_task.result.find("=== Web Search ===") != std::string::npos,
          "AI agent should return collected results if the model ignores search convergence");
    Check(stubborn_search_llm->requests.size() == 3,
          "ignored search convergence should stop without an unbounded model loop");

    auto empty_weather_search_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse first_empty_weather_search;
    first_empty_weather_search.success = true;
    first_empty_weather_search.tool_calls.push_back(
        {"call-weather-1", "web_search", R"json({"query":"武汉 今日天气"})json"});
    devops::llm::LlmResponse second_empty_weather_search;
    second_empty_weather_search.success = true;
    second_empty_weather_search.tool_calls.push_back(
        {"call-weather-2", "web_search", R"json({"query":"武汉 天气"})json"});
    devops::llm::LlmResponse unavailable_weather_answer;
    unavailable_weather_answer.success = true;
    unavailable_weather_answer.content = "当前搜索 Provider 没有返回武汉天气数据。";
    empty_weather_search_llm->responses = {first_empty_weather_search, second_empty_weather_search,
                                           unavailable_weather_answer};

    devops::agent::Agent empty_weather_search_agent(empty_weather_search_llm);
    auto empty_weather_task = empty_weather_search_agent.CreateTask("武汉今天天气怎样？");
    empty_weather_task = empty_weather_search_agent.RunTask(empty_weather_task);
    Check(empty_weather_task.status == TaskStatus::Done &&
              empty_weather_task.result == "当前搜索 Provider 没有返回武汉天气数据。",
          "general weather questions should stop cleanly when live search has no results");
    if (empty_weather_search_llm->requests.size() == 3) {
        const auto& final_weather_request = empty_weather_search_llm->requests[2];
        const bool still_has_web_search = std::any_of(
            final_weather_request.tools.begin(), final_weather_request.tools.end(),
            [](const devops::llm::LlmToolDefinition& tool) { return tool.name == "web_search"; });
        Check(!still_has_web_search,
              "web search should close after two empty attempts instead of looping");
        Check(final_weather_request.messages.back().content.find(
                  "Two searches returned no usable results") != std::string::npos,
              "empty searches should ask the model for a clear limitation answer");
    }

    const std::string large_tool_output(9000, 'x');
    {
        std::ofstream file("large-ai-tool-output.txt");
        file << large_tool_output;
    }
    auto large_output_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse large_output_tool_response;
    large_output_tool_response.success = true;
    large_output_tool_response.tool_calls.push_back(
        {"call-large-read", "read_file", R"json({"path":"large-ai-tool-output.txt"})json"});
    devops::llm::LlmResponse large_output_final_response;
    large_output_final_response.success = true;
    large_output_final_response.content = "Read the file.";
    large_output_llm->responses = {large_output_tool_response, large_output_final_response};

    devops::agent::Agent large_output_agent(large_output_llm);
    auto large_output_task = large_output_agent.CreateTask("Read large-ai-tool-output.txt.");
    large_output_task = large_output_agent.RunTask(large_output_task);
    Check(large_output_task.status == TaskStatus::Done,
          "AI agent should complete after reading a large tool result");
    if (large_output_llm->requests.size() == 2) {
        const std::string& returned_tool_output =
            large_output_llm->requests[1].messages.back().content;
        Check(returned_tool_output.size() <= 8000 &&
                  returned_tool_output.find("Tool output truncated") != std::string::npos,
              "AI agent should cap oversized tool results before sending them to the model");
    }
    fs::remove("large-ai-tool-output.txt", error_code);

    auto guarded_mutation_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse unverified_response;
    unverified_response.success = true;
    unverified_response.content = "The file already has the requested content.";
    devops::llm::LlmResponse verify_file_response;
    verify_file_response.success = true;
    verify_file_response.tool_calls.push_back(
        {"call-verify-file", "read_file", R"json({"path":"flow.txt"})json"});
    devops::llm::LlmResponse update_file_response;
    update_file_response.success = true;
    update_file_response.tool_calls.push_back(
        {"call-update-file", "edit_file",
         R"json({"path":"flow.txt","old_text":"goodbye world","new_text":"final value"})json"});
    devops::llm::LlmResponse verified_final_response;
    verified_final_response.success = true;
    verified_final_response.content = "I updated the file after verifying its current content.";
    guarded_mutation_llm->responses = {unverified_response, verify_file_response,
                                       update_file_response, verified_final_response};

    devops::agent::Agent guarded_mutation_agent(guarded_mutation_llm);
    auto guarded_mutation_task =
        guarded_mutation_agent.CreateTask("Modify flow.txt to contain final value.");
    guarded_mutation_task = guarded_mutation_agent.RunTask(guarded_mutation_task);
    Check(guarded_mutation_task.status == TaskStatus::NeedPermission,
          "file content changes should wait for user permission");
    guarded_mutation_task = guarded_mutation_agent.RunTask(guarded_mutation_task, true);
    Check(guarded_mutation_task.status == TaskStatus::Done,
          "mutation tasks should complete after the model updates the current file state");
    Check(guarded_mutation_task.result == "I updated the file after verifying its current content.",
          "mutation tasks should not accept an unverified first response");
    Check(guarded_mutation_llm->requests.size() == 4,
          "mutation tasks should inspect and update the file after an unverified model response");

    auto read_only_mutation_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse read_only_tool_response;
    read_only_tool_response.success = true;
    read_only_tool_response.tool_calls.push_back(
        {"call-read-only", "read_file", R"json({"path":"flow.txt"})json"});
    devops::llm::LlmResponse read_only_final_response;
    read_only_final_response.success = true;
    read_only_final_response.content = "The file already has final value; no change is needed.";
    read_only_mutation_llm->responses = {read_only_tool_response, read_only_final_response};

    devops::agent::Agent read_only_mutation_agent(read_only_mutation_llm);
    auto read_only_mutation_task =
        read_only_mutation_agent.CreateTask("Modify flow.txt to contain final value.");
    read_only_mutation_task = read_only_mutation_agent.RunTask(read_only_mutation_task);
    Check(read_only_mutation_task.status == TaskStatus::Done,
          "verified no-op file content changes should complete without writing");
    Check(
        read_only_mutation_task.result == "The file already has final value; no change is needed.",
        "read-only inspection should allow an explicit no-change response");
    Check(read_only_mutation_llm->requests.size() == 2,
          "verified no-op file content changes should not request a write tool call");

    auto unconfirmed_change_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse unconfirmed_read_response;
    unconfirmed_read_response.success = true;
    unconfirmed_read_response.tool_calls.push_back(
        {"call-unconfirmed-read", "read_file", R"json({"path":"flow.txt"})json"});
    devops::llm::LlmResponse unconfirmed_change_response;
    unconfirmed_change_response.success = true;
    unconfirmed_change_response.content = "The file was updated.";
    devops::llm::LlmResponse repeated_unconfirmed_change_response;
    repeated_unconfirmed_change_response.success = true;
    repeated_unconfirmed_change_response.content = "The file was updated.";
    unconfirmed_change_llm->responses = {unconfirmed_read_response, unconfirmed_change_response,
                                         repeated_unconfirmed_change_response};

    devops::agent::Agent unconfirmed_change_agent(unconfirmed_change_llm);
    auto unconfirmed_change_task =
        unconfirmed_change_agent.CreateTask("Modify flow.txt to contain final value.");
    unconfirmed_change_task = unconfirmed_change_agent.RunTask(unconfirmed_change_task);
    Check(unconfirmed_change_task.status == TaskStatus::Failed,
          "reading a file must not satisfy a claimed file content change");
    Check(unconfirmed_change_task.error.find("No changes were made.") != std::string::npos,
          "read-only inspection must not justify a file change claim");
    Check(unconfirmed_change_llm->requests.size() == 3,
          "claimed file content changes should require a write or edit tool call");

    auto rejected_mutation_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse rejected_tool_response;
    rejected_tool_response.success = true;
    rejected_tool_response.tool_calls.push_back(
        {"call-unsupported-tool", "unsupported_tool", R"json({})json"});
    devops::llm::LlmResponse unsupported_tool_final_response;
    unsupported_tool_final_response.success = true;
    unsupported_tool_final_response.content = "The file was updated.";
    devops::llm::LlmResponse repeated_unsupported_tool_final_response;
    repeated_unsupported_tool_final_response.success = true;
    repeated_unsupported_tool_final_response.content = "The file was updated.";
    rejected_mutation_llm->responses = {rejected_tool_response, unsupported_tool_final_response,
                                        repeated_unsupported_tool_final_response};

    devops::agent::Agent rejected_mutation_agent(rejected_mutation_llm);
    auto rejected_mutation_task =
        rejected_mutation_agent.CreateTask("Modify flow.txt to contain goodbye world.");
    rejected_mutation_task = rejected_mutation_agent.RunTask(rejected_mutation_task);
    Check(rejected_mutation_task.status == TaskStatus::Failed,
          "rejected AI tool calls must not satisfy a mutation task");
    Check(rejected_mutation_task.error.find("No changes were made.") != std::string::npos,
          "mutation tasks must report that no change occurred after failed tool execution");
    Check(rejected_mutation_llm->requests.size() == 3,
          "mutation tasks should reject a final answer after an unsupported tool call");

    auto irrelevant_tool_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse web_search_response;
    web_search_response.success = true;
    web_search_response.tool_calls.push_back(
        {"call-web-search", "web_search", R"json({"query":"file editing"})json"});
    devops::llm::LlmResponse irrelevant_tool_final_response;
    irrelevant_tool_final_response.success = true;
    irrelevant_tool_final_response.content = "The file was updated.";
    devops::llm::LlmResponse repeated_irrelevant_tool_final_response;
    repeated_irrelevant_tool_final_response.success = true;
    repeated_irrelevant_tool_final_response.content = "The file was updated.";
    irrelevant_tool_llm->responses = {web_search_response, irrelevant_tool_final_response,
                                      repeated_irrelevant_tool_final_response};

    devops::agent::Agent irrelevant_tool_agent(irrelevant_tool_llm);
    auto irrelevant_tool_task =
        irrelevant_tool_agent.CreateTask("Modify flow.txt to contain goodbye world.");
    irrelevant_tool_task = irrelevant_tool_agent.RunTask(irrelevant_tool_task);
    Check(irrelevant_tool_task.status == TaskStatus::Failed,
          "non-local AI tools must not satisfy a mutation task");
    Check(irrelevant_tool_task.error.find("No changes were made.") != std::string::npos,
          "web search results must not justify a local change claim");
    Check(irrelevant_tool_llm->requests.size() == 3,
          "mutation tasks should reject a final answer after an irrelevant tool call");

    auto safe_shell_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse safe_shell_response;
    safe_shell_response.success = true;
    safe_shell_response.tool_calls.push_back(
        {"call-agent-ls", "shell_command", R"json({"command":"ls"})json"});
    devops::llm::LlmResponse safe_shell_final_response;
    safe_shell_final_response.success = true;
    safe_shell_final_response.content = "Listed the project files.";
    safe_shell_llm->responses = {safe_shell_response, safe_shell_final_response};

    devops::agent::Agent safe_shell_agent(safe_shell_llm);
    auto safe_shell_task = safe_shell_agent.CreateTask("List the project files.");
    safe_shell_task = safe_shell_agent.RunTask(safe_shell_task);
    Check(safe_shell_task.status == TaskStatus::Done,
          "AI safe shell commands should follow PermissionManager auto-approval");
    Check(safe_shell_llm->requests.size() == 2,
          "AI safe shell commands should return their result to the model");

    auto dangerous_shell_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse dangerous_shell_response;
    dangerous_shell_response.success = true;
    dangerous_shell_response.tool_calls.push_back(
        {"call-agent-rm", "shell_command", R"json({"command":"rm -rf ai-shell-test"})json"});
    dangerous_shell_llm->responses = {dangerous_shell_response};

    devops::agent::Agent dangerous_shell_agent(dangerous_shell_llm);
    auto dangerous_shell_task = dangerous_shell_agent.CreateTask("Remove ai-shell-test.");
    dangerous_shell_task = dangerous_shell_agent.RunTask(dangerous_shell_task);
    Check(dangerous_shell_task.status == TaskStatus::NeedPermission,
          "AI dangerous shell commands should wait for PermissionManager approval");
    Check(dangerous_shell_task.permission_request.action == "shell_exec" &&
              dangerous_shell_task.permission_request.risk_level ==
                  devops::permission::RiskLevel::High,
          "AI shell permission requests should preserve PermissionManager classification");

    auto permission_agent_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse write_request_response;
    write_request_response.success = true;
    write_request_response.tool_calls.push_back(
        {"call-agent-write", "write_file",
         R"json({"path":"ai-agent-test.txt","content":"created\nby AI"})json"});
    devops::llm::LlmResponse final_write_response;
    final_write_response.success = true;
    final_write_response.content = "The file was created.";
    permission_agent_llm->responses = {write_request_response, final_write_response};

    devops::agent::Agent permission_agent(permission_agent_llm);
    auto permission_task = permission_agent.CreateTask("Create ai-agent-test.txt.");
    permission_task = permission_agent.RunTask(permission_task);
    Check(permission_task.status == TaskStatus::NeedPermission,
          "AI file writes should wait for user permission");
    if (!permission_agent_llm->requests.empty()) {
        const auto has_mutation_constraint = std::any_of(
            permission_agent_llm->requests.front().messages.begin(),
            permission_agent_llm->requests.front().messages.end(),
            [](const devops::llm::LlmMessage& message) {
                return message.role == devops::llm::LlmRole::System &&
                       message.content.find("may change local state") != std::string::npos;
            });
        Check(has_mutation_constraint,
              "AI file changes should add a tool-use constraint to the model request");
    }
    permission_task = permission_agent.RunTask(permission_task, true);
    Check(permission_task.status == TaskStatus::Done,
          "AI task should resume after the user approves its tool call");
    Check(permission_task.error.empty(),
          "successful permission resume should clear the previous permission error");
    Check(ReadTextFile("ai-agent-test.txt") == "created\nby AI",
          "approved AI file writes should preserve multiline tool content");
    fs::remove("ai-agent-test.txt", error_code);

    auto chinese_change_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse chinese_change_claim;
    chinese_change_claim.success = true;
    chinese_change_claim.content = "The traversal was changed.";
    chinese_change_llm->responses = {chinese_change_claim, chinese_change_claim};

    devops::agent::Agent chinese_change_agent(chinese_change_llm);
    auto chinese_change_task = chinese_change_agent.CreateTask("把后序遍历改成中序遍历呢");
    chinese_change_task = chinese_change_agent.RunTask(chinese_change_task);
    Check(chinese_change_task.status == TaskStatus::Failed,
          "Chinese change requests should require a successful mutation tool call");
    Check(chinese_change_llm->requests.size() == 2,
          "Chinese change requests should retry a tool-free success claim once");

    {
        std::ofstream file("ai-edit-multiline.txt");
        file << "first => value\nsecond line";
    }
    auto multiline_edit_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse multiline_edit_response;
    multiline_edit_response.success = true;
    multiline_edit_response.tool_calls.push_back(
        {"call-agent-edit-multiline", "edit_file",
         R"json({"path":"ai-edit-multiline.txt","old_text":"first => value\nsecond line","new_text":"updated => value\nnext line"})json"});
    devops::llm::LlmResponse multiline_edit_final_response;
    multiline_edit_final_response.success = true;
    multiline_edit_final_response.content = "The multiline content was updated.";
    multiline_edit_llm->responses = {multiline_edit_response, multiline_edit_final_response};

    devops::agent::Agent multiline_edit_agent(multiline_edit_llm);
    auto multiline_edit_task =
        multiline_edit_agent.CreateTask("Modify ai-edit-multiline.txt with the requested text.");
    multiline_edit_task = multiline_edit_agent.RunTask(multiline_edit_task);
    Check(multiline_edit_task.status == TaskStatus::NeedPermission,
          "AI multiline edits should wait for user permission");
    multiline_edit_task = multiline_edit_agent.RunTask(multiline_edit_task, true);
    Check(multiline_edit_task.status == TaskStatus::Done,
          "approved AI multiline edits should complete");
    Check(ReadTextFile("ai-edit-multiline.txt") == "updated => value\nnext line",
          "AI edit_file should preserve structured multiline arguments");
    fs::remove("ai-edit-multiline.txt", error_code);

    {
        std::ofstream file("ai-edit-crlf.txt", std::ios::binary);
        file << "first line\r\nsecond line\r\n";
    }
    auto crlf_edit_llm = std::make_shared<FakeLlmClient>();
    devops::llm::LlmResponse crlf_edit_response;
    crlf_edit_response.success = true;
    crlf_edit_response.tool_calls.push_back(
        {"call-agent-edit-crlf", "edit_file",
         R"json({"path":"ai-edit-crlf.txt","old_text":"first line\nsecond line","new_text":"updated line\nnext line"})json"});
    devops::llm::LlmResponse crlf_edit_final_response;
    crlf_edit_final_response.success = true;
    crlf_edit_final_response.content = "The CRLF content was updated.";
    crlf_edit_llm->responses = {crlf_edit_response, crlf_edit_final_response};

    devops::agent::Agent crlf_edit_agent(crlf_edit_llm);
    auto crlf_edit_task = crlf_edit_agent.CreateTask("Modify ai-edit-crlf.txt.");
    crlf_edit_task = crlf_edit_agent.RunTask(crlf_edit_task);
    Check(crlf_edit_task.status == TaskStatus::NeedPermission,
          "AI CRLF edits should wait for user permission");
    crlf_edit_task = crlf_edit_agent.RunTask(crlf_edit_task, true);
    Check(crlf_edit_task.status == TaskStatus::Done,
          "AI edits should match LF tool arguments against CRLF files");
    Check(ReadBinaryFile("ai-edit-crlf.txt") == "updated line\r\nnext line\r\n",
          "AI CRLF edits should preserve the replacement text");
    fs::remove("ai-edit-crlf.txt", error_code);

    devops::llm::DeepSeekConfig missing_key_config;
    missing_key_config.api_key.clear();
    devops::llm::DeepSeekClient missing_key_client(missing_key_config, deepseek_http_client);
    const auto missing_key_response = missing_key_client.Complete(llm_request);
    Check(!missing_key_response.success &&
              missing_key_response.error == "DEEPSEEK_API_KEY is not configured.",
          "DeepSeek client should reject a missing API key before sending a request");

    devops::agent::Agent help_agent;
    auto help_task = help_agent.CreateTask("help");
    help_task = help_agent.RunTask(help_task);
    Check(help_task.status == TaskStatus::Done, "help command should complete successfully");
    Check(help_task.result.find("web search <query>") != std::string::npos,
          "help command should list web search");

    devops::agent::Agent rerun_context_agent;
    auto stale_context_task = rerun_context_agent.CreateTask("unknown-before-rerun-clear");
    stale_context_task = rerun_context_agent.RunTask(stale_context_task);
    auto saved_clear_task = rerun_context_agent.CreateTask("context clear");
    saved_clear_task = rerun_context_agent.RunTask(saved_clear_task);
    auto new_context_task = rerun_context_agent.CreateTask("read flow.txt");
    new_context_task = rerun_context_agent.RunTask(new_context_task);
    auto rerun_clear_task = rerun_context_agent.CreateTask("rerun " + saved_clear_task.id);
    rerun_clear_task = rerun_context_agent.RunTask(rerun_clear_task);
    Check(rerun_clear_task.status == TaskStatus::Done,
          "rerun of context clear should complete successfully");
    auto empty_context_task = rerun_context_agent.CreateTask("context");
    empty_context_task = rerun_context_agent.RunTask(empty_context_task);
    Check(empty_context_task.result == "No context found.",
          "rerun of context clear should clear the active agent context");
    Check(empty_context_task.result.find("unknown-before-rerun-clear") == std::string::npos,
          "rerun of context clear should not restore old context messages");
    Check(empty_context_task.result.find("read flow.txt") == std::string::npos,
          "rerun of context clear should remove messages added after the original clear");

    devops::agent::Agent agent;
    auto denied_task = agent.CreateTask("shell rm -rf temp");
    denied_task = agent.RunTask(denied_task);
    Check(denied_task.status == TaskStatus::NeedPermission,
          "dangerous command should pause for permission");
    denied_task = agent.DenyPermission(denied_task);
    Check(denied_task.status == TaskStatus::Failed, "denied task should fail");

    Task loaded_denied_task;
    Check(storage.LoadTask(denied_task.id, loaded_denied_task),
          "denied task should remain in history");
    Check(loaded_denied_task.error == "Permission denied by user.",
          "denial reason should be persisted");

    fs::remove("flow.txt", error_code);
    fs::remove("permission-test-rules.json", error_code);
    fs::remove("mcp-fixture-config.json", error_code);
    fs::remove("mcp-failing-config.json", error_code);
    fs::remove("data/context-test.json", error_code);
    fs::remove("data/context-test-corrupt.json", error_code);
    fs::remove("data/context-limited.json", error_code);
    fs::remove("data/context-byte-limited.json", error_code);
    fs::remove("data/context-oversized.json", error_code);
    fs::remove("data/context-empty-task.json", error_code);
    fs::remove("data/context-load-limited.json", error_code);
    fs::remove_all("data", error_code);
    fs::remove("logs/execution.log", error_code);

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }

    std::cout << "All core tests passed\n";
    return 0;
}
