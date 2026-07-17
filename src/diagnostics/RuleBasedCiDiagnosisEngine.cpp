#include "diagnostics/RuleBasedCiDiagnosisEngine.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace devops::diagnostics {
namespace {

struct DiagnosisRule {
    std::string code;
    FindingSeverity severity = FindingSeverity::Info;
    std::string title;
    std::string root_cause;
    std::vector<std::string> patterns;
    std::vector<std::string> suggested_actions;
    bool retryable = false;
};

std::string ToLowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool ContainsAny(const std::string& content, const std::vector<std::string>& patterns) {
    return std::any_of(patterns.begin(), patterns.end(), [&content](const std::string& pattern) {
        return content.find(pattern) != std::string::npos;
    });
}

std::vector<std::size_t> MatchingEvidenceIndices(const CiDiagnosisRequest& request,
                                                 const DiagnosisRule& rule) {
    std::vector<std::size_t> indices;
    for (std::size_t index = 0; index < request.evidence.size(); ++index) {
        const std::string content = ToLowerAscii(request.evidence[index].content);
        if (ContainsAny(content, rule.patterns)) {
            indices.push_back(index);
        }
    }
    return indices;
}

bool EvidenceContainsAny(const CiDiagnosisRequest& request, const std::vector<std::size_t>& indices,
                         const std::vector<std::string>& patterns) {
    return std::any_of(indices.begin(), indices.end(), [&](std::size_t index) {
        return index < request.evidence.size() &&
               ContainsAny(ToLowerAscii(request.evidence[index].content), patterns);
    });
}

int SeverityRank(FindingSeverity severity) {
    switch (severity) {
        case FindingSeverity::Critical:
            return 4;
        case FindingSeverity::Error:
            return 3;
        case FindingSeverity::Warning:
            return 2;
        case FindingSeverity::Info:
            return 1;
    }
    return 0;
}

std::vector<DiagnosisRule> BuildRules() {
    return {
        {
            "docker_image_pull_failed",
            FindingSeverity::Critical,
            "Docker image pull failed",
            "The runner could not download the job image, so the build script never started.",
            {"failed to pull image", "error pulling image", "pull access denied",
             "failed to resolve source metadata", "manifest unknown"},
            {"Retry the job once if the failure is a transient timeout or cancellation.",
             "Verify the runner can reach the container registry and resolve its DNS.",
             "Use a registry mirror or a pre-pulled image when external registry access is slow.",
             "Check the image name and registry credentials for access or manifest errors."},
            true,
        },
        {
            "runner_unavailable",
            FindingSeverity::Critical,
            "No compatible GitLab Runner is available",
            "The job is pending because no active runner matches the project and job tags.",
            {"this job is stuck because", "no runners online", "no active runners",
             "no runners that match", "there are no runners", "job is pending"},
            {"Verify that a project or group runner is online and not paused.",
             "Make the job tags match the runner tags exactly.",
             "Allow untagged jobs on the runner or remove unnecessary job tags.",
             "Check whether protected-branch settings prevent this runner from accepting the job."},
            false,
        },
        {
            "git_remote_ref_missing",
            FindingSeverity::Error,
            "GitLab job source branch or tag is missing",
            "The runner could not fetch the source ref requested by the job, so no build script "
            "or test command started.",
            {"fatal: couldn't find remote ref refs/heads/",
             "fatal: couldn't find remote ref refs/tags/",
             "fatal: could not find remote ref refs/heads/",
             "fatal: could not find remote ref refs/tags/"},
            {"Confirm that the failed job's branch or tag still exists on the GitLab remote.",
             "Restore or push the missing ref, then retry the job; no local source-code change "
             "can repair a missing remote ref.",
             "If the ref was intentionally deleted, diagnose a failed job from an existing "
             "branch or commit instead."},
            false,
        },
        {
            "network_failure",
            FindingSeverity::Error,
            "Network request failed or timed out",
            "A required network request did not finish successfully.",
            {"timeout was reached", "timed out", "connection reset", "connection refused",
             "could not resolve host", "temporary failure in name resolution",
             "network is unreachable", "tls handshake timeout", "context canceled"},
            {"Retry once to rule out a transient network failure.",
             "Check runner DNS, proxy variables, firewall rules, and outbound connectivity.",
             "Increase the relevant timeout only after confirming the endpoint is reachable."},
            true,
        },
        {
            "gitlab_ci_yaml_invalid",
            FindingSeverity::Error,
            "GitLab CI configuration is invalid",
            "GitLab rejected the pipeline configuration before a job could execute.",
            {"this gitlab ci configuration is invalid", "yaml invalid", "invalid yaml",
             "included file does not have valid yaml syntax", "pipeline cannot be run",
             "jobs config should be a hash", "jobs: config should be a hash"},
            {"Validate .gitlab-ci.yml and every included YAML file before retrying the pipeline.",
             "Check GitLab rules, needs, stage names, and YAML indentation near the first error.",
             "Use the GitLab CI Lint view or the repository CI smoke YAML check locally."},
            false,
        },
        {
            "gitlab_artifact_access_failed",
            FindingSeverity::Error,
            "GitLab artifact download or authorization failed",
            "A job could not retrieve a required artifact, often because it is missing or the "
            "runner was denied access.",
            {"could not download artifacts", "unable to download artifacts",
             "failed to download artifacts", "artifacts download failed",
             "failed to extract artifacts", "coordinator 403 forbidden"},
            {"Verify the upstream job completed successfully and produced the requested artifact "
             "path.",
             "Check needs/dependencies and artifact expiration before making a downstream job "
             "depend on it.",
             "For shell runners, rebuild the required target in the downstream job when artifact "
             "authorization is unavailable."},
            false,
        },
        {
            "gitlab_cache_failed",
            FindingSeverity::Warning,
            "GitLab cache restore or upload failed",
            "The cache was unavailable or corrupt; the job may be slower or fail if it relied on "
            "cached dependencies.",
            {"failed to extract cache", "failed to pull cache", "failed to download cache",
             "failed to save cache", "failed to upload cache"},
            {"Retry once if the cache backend had a transient error.",
             "Clear or version the cache key when cached files are incompatible or corrupt.",
             "Keep the build independent of cache contents by installing required dependencies "
             "explicitly."},
            true,
        },
        {
            "disk_exhausted",
            FindingSeverity::Critical,
            "Runner disk space is exhausted",
            "The runner could not create or write a required file because its filesystem or quota "
            "is full.",
            {"no space left on device", "disk quota exceeded", "enospc", "write error: no space"},
            {"Free runner disk space and remove stale build directories, caches, Docker images, or "
             "artifacts.",
             "Add workspace cleanup and cache retention limits before retrying the job.",
             "Increase the runner disk allocation if cleanup cannot keep up with the build "
             "output."},
            false,
        },
        {
            "platform_toolchain_mismatch",
            FindingSeverity::Error,
            "Runner compiler toolchain does not match the project configuration",
            "The job selected a compiler, SDK, or linker that is unavailable or incompatible on "
            "this runner platform.",
            {"xcrun: error", "invalid active developer path", "sdk 'macosx' cannot be located",
             "cl.exe is not recognized", "error msb8020", "unknown argument: '-fuse-ld=gold'",
             "library not found for -lstdc++"},
            {"Inspect the runner OS, compiler version, SDK, and CMake generator used by the "
             "failing job.",
             "Keep platform-specific compiler and linker flags behind CMake platform checks.",
             "Reproduce with the same toolchain locally or assign the job to a compatible runner "
             "tag."},
            false,
        },
        {
            "missing_dependency",
            FindingSeverity::Error,
            "Build dependency is missing",
            "CMake or the compiler could not locate a required package, header, library, or tool.",
            {"could not find a package configuration file", "could not find cmake_root",
             "could not find curl", "could not find nlohmann_json", "no package '",
             "fatal error: 'curl/", "fatal error: 'nlohmann/", "command not found"},
            {"Install the missing dependency in the runner image or host environment.",
             "Set CMAKE_PREFIX_PATH or the package-specific *_DIR variable when needed.",
             "Keep local and CI dependency installation steps consistent."},
            false,
        },
        {
            "cmake_configuration_failed",
            FindingSeverity::Error,
            "CMake configuration failed",
            "CMake could not generate a valid build tree from the project configuration.",
            {"cmake error at", "cmake error:", "configuring incomplete, errors occurred",
             "the source directory does not appear to contain cmakelists.txt"},
            {"Read the first CMake error in the log; later messages are often consequences.",
             "Verify CMakeLists.txt syntax, source paths, generator, and required packages.",
             "Reproduce with `cmake -S . -B build` in a clean build directory."},
            false,
        },
        {
            "cmake_build_target_missing",
            FindingSeverity::Error,
            "CMake build target does not exist",
            "The CI build command references a target that is not declared by the configured "
            "CMake project.",
            {"no rule to make target", "unknown target"},
            {"Compare the target in .gitlab-ci.yml with add_executable, add_library, and "
             "add_custom_target declarations.",
             "Correct the target name, then configure and build in a local verification "
             "directory."},
            false,
        },
        {
            "compilation_failed",
            FindingSeverity::Error,
            "Compilation or linking failed",
            "The compiler or linker rejected the current source code or link inputs.",
            {": error:", "fatal error:", "compilation terminated", "undefined reference to",
             "linker command failed", "no viable overloaded", "redefinition of"},
            {"Start with the first compiler error; later errors may be cascading failures.",
             "Rebuild the failing target locally with the same compiler and flags.",
             "Check recent source, header, CMake target, and platform-specific changes."},
            false,
        },
        {
            "tests_failed",
            FindingSeverity::Error,
            "CTest reported failing tests",
            "The project compiled, but one or more automated tests failed.",
            {"the following tests failed", "errors while running ctest", "***failed"},
            {"Run `ctest --test-dir build --output-on-failure` locally.",
             "Fix the first failing assertion and rerun the smallest relevant test.",
             "Check for platform, working-directory, environment, and fixture differences."},
            false,
        },
    };
}

CiRunStatus InferStatus(const CiDiagnosisRequest& request) {
    if (request.observed_status != CiRunStatus::Unknown) {
        return request.observed_status;
    }

    std::string combined;
    bool has_nonzero_exit = false;
    for (const auto& evidence : request.evidence) {
        combined += ToLowerAscii(evidence.content);
        combined.push_back('\n');
        has_nonzero_exit = has_nonzero_exit || evidence.exit_code > 0;
    }

    if (ContainsAny(combined,
                    {"job canceled", "job cancelled", "pipeline canceled", "pipeline cancelled"})) {
        return CiRunStatus::Canceled;
    }
    if (has_nonzero_exit ||
        ContainsAny(combined, {"error: job failed", "job failed", "the following tests failed",
                               "configuring incomplete, errors occurred"})) {
        return CiRunStatus::Failed;
    }
    if (ContainsAny(combined, {"this job is stuck because", "no runners online",
                               "no active runners", "job is pending"})) {
        return CiRunStatus::Pending;
    }
    if (ContainsAny(combined, {"job succeeded", "100% tests passed", "pipeline passed"})) {
        return CiRunStatus::Passed;
    }
    if (ContainsAny(combined, {"running with gitlab-runner", "executing step_script stage"})) {
        return CiRunStatus::Running;
    }
    return CiRunStatus::Unknown;
}

void AppendUnique(std::vector<std::string>& values, const std::string& value) {
    if (std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

std::string BuildSummary(const CiDiagnosisReport& report) {
    switch (report.status) {
        case CiRunStatus::Passed:
            return "CI run passed; no known failure pattern was detected.";
        case CiRunStatus::Failed:
            if (report.findings.empty()) {
                return "CI run failed, but the supplied evidence did not match a known rule.";
            }
            return "CI run failed with " + std::to_string(report.findings.size()) +
                   " finding(s). Primary cause: " + report.findings.front().title + ".";
        case CiRunStatus::Pending:
            return report.findings.empty()
                       ? "CI run is pending; more runner or pipeline evidence is required."
                       : "CI run is pending. Primary cause: " + report.findings.front().title + ".";
        case CiRunStatus::Running:
            return "CI run is still running; the diagnosis may be incomplete.";
        case CiRunStatus::Canceled:
            return "CI run was canceled before completion.";
        case CiRunStatus::Unknown:
            return report.findings.empty()
                       ? "CI status is unknown; provide a complete GitLab job log."
                       : "CI status is unknown, but known failure patterns were detected.";
    }
    return "CI status is unknown.";
}

}  // namespace

std::string RuleBasedCiDiagnosisEngine::Name() const {
    return "rule-based";
}

CiDiagnosisReport RuleBasedCiDiagnosisEngine::Diagnose(const CiDiagnosisRequest& request) const {
    CiDiagnosisReport report;
    report.status = InferStatus(request);

    if (request.max_findings > 0) {
        for (const auto& rule : BuildRules()) {
            const auto evidence_indices = MatchingEvidenceIndices(request, rule);
            if (evidence_indices.empty()) {
                continue;
            }

            CiFinding finding;
            finding.code = rule.code;
            finding.severity = rule.severity;
            finding.title = rule.title;
            finding.root_cause = rule.root_cause;
            finding.evidence_indices = evidence_indices;
            finding.suggested_actions = rule.suggested_actions;
            finding.retryable =
                rule.code == "docker_image_pull_failed"
                    ? EvidenceContainsAny(request, evidence_indices,
                                          {"timeout", "timed out", "context canceled",
                                           "connection reset", "temporary failure"})
                    : rule.retryable;
            report.findings.push_back(std::move(finding));
        }

        std::stable_sort(report.findings.begin(), report.findings.end(),
                         [](const CiFinding& left, const CiFinding& right) {
                             return SeverityRank(left.severity) > SeverityRank(right.severity);
                         });
        if (report.findings.size() > request.max_findings) {
            report.findings.resize(request.max_findings);
        }
    }

    if (report.status == CiRunStatus::Unknown &&
        std::any_of(report.findings.begin(), report.findings.end(), [](const CiFinding& finding) {
            return finding.severity == FindingSeverity::Error ||
                   finding.severity == FindingSeverity::Critical;
        })) {
        report.status = CiRunStatus::Failed;
    }

    if (report.status == CiRunStatus::Failed && report.findings.empty() &&
        request.max_findings > 0) {
        CiFinding finding;
        finding.code = "unclassified_failure";
        finding.severity = FindingSeverity::Warning;
        finding.title = "CI failure needs more evidence";
        finding.root_cause =
            "The job failed, but the supplied evidence does not match a known diagnosis rule.";
        for (std::size_t index = 0; index < request.evidence.size(); ++index) {
            finding.evidence_indices.push_back(index);
        }
        finding.suggested_actions = {
            "Collect the complete job log, including the first error and final exit status.",
            "Reproduce the failing CI command locally with verbose output."};
        report.findings.push_back(std::move(finding));
    }

    for (const auto& finding : report.findings) {
        for (const auto& action : finding.suggested_actions) {
            AppendUnique(report.next_actions, action);
            if (report.next_actions.size() >= 6) {
                break;
            }
        }
        if (report.next_actions.size() >= 6) {
            break;
        }
    }

    if (report.next_actions.empty() && report.status != CiRunStatus::Passed) {
        report.next_actions.push_back("Provide the complete GitLab job log and exit code.");
    }

    const bool has_truncated_evidence =
        std::any_of(request.evidence.begin(), request.evidence.end(),
                    [](const CiEvidence& evidence) { return evidence.truncated; });
    report.complete =
        !request.evidence.empty() && !has_truncated_evidence &&
        (report.status == CiRunStatus::Passed || report.status == CiRunStatus::Failed ||
         report.status == CiRunStatus::Canceled);
    report.summary = BuildSummary(report);
    return report;
}

std::string ToString(CiRunStatus status) {
    switch (status) {
        case CiRunStatus::Unknown:
            return "unknown";
        case CiRunStatus::Pending:
            return "pending";
        case CiRunStatus::Running:
            return "running";
        case CiRunStatus::Passed:
            return "passed";
        case CiRunStatus::Failed:
            return "failed";
        case CiRunStatus::Canceled:
            return "canceled";
    }
    return "unknown";
}

std::string ToString(FindingSeverity severity) {
    switch (severity) {
        case FindingSeverity::Info:
            return "info";
        case FindingSeverity::Warning:
            return "warning";
        case FindingSeverity::Error:
            return "error";
        case FindingSeverity::Critical:
            return "critical";
    }
    return "info";
}

std::string FormatCiDiagnosisReport(const CiDiagnosisReport& report,
                                    const CiDiagnosisRequest& request) {
    std::ostringstream output;
    output << "=== CI Diagnosis ===\n";
    if (request.target.provider == CiProvider::GitLab) {
        output << "Provider: GitLab\n";
        if (!request.target.pipeline_id.empty()) {
            output << "Pipeline: " << request.target.pipeline_id << "\n";
        }
        if (!request.target.job_id.empty()) {
            output << "Job: " << request.target.job_id << "\n";
        }
        if (!request.target.branch.empty()) {
            output << "Branch: " << request.target.branch << "\n";
        }
        if (!request.target.commit_sha.empty()) {
            output << "Commit: " << request.target.commit_sha << "\n";
        }
        if (!request.target.pipeline_url.empty()) {
            output << "URL: " << request.target.pipeline_url << "\n";
        }
    }
    output << "Status: " << ToString(report.status) << "\n";
    output << "Summary: " << report.summary << "\n";
    output << "Complete: " << (report.complete ? "yes" : "no") << "\n";
    output << "Findings (" << report.findings.size() << "):\n";

    if (report.findings.empty()) {
        output << "  None.\n";
    }

    for (const auto& finding : report.findings) {
        output << "[" << ToString(finding.severity) << "] " << finding.code << " - "
               << finding.title << "\n";
        output << "  Root cause: " << finding.root_cause << "\n";
        output << "  Retryable: " << (finding.retryable ? "yes" : "no") << "\n";
        output << "  Evidence:";
        for (const std::size_t index : finding.evidence_indices) {
            output << " #" << index + 1;
            if (index < request.evidence.size() && !request.evidence[index].source.empty()) {
                output << "(" << request.evidence[index].source << ")";
            }
            if (index < request.evidence.size() && request.evidence[index].truncated) {
                output << "[truncated]";
            }
        }
        output << "\n";
        for (const auto& action : finding.suggested_actions) {
            output << "  - " << action << "\n";
        }
    }

    output << "Next actions:\n";
    if (report.next_actions.empty()) {
        output << "  None.\n";
    } else {
        for (const auto& action : report.next_actions) {
            output << "  - " << action << "\n";
        }
    }
    return output.str();
}

}  // namespace devops::diagnostics
