#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace devops::diagnostics {

// The CI diagnosis engine is side-effect free. A controller must collect logs,
// files, and command results through ToolDispatcher before creating a request.
enum class CiProvider { Unknown, GitLab };

enum class CiRunStatus { Unknown, Pending, Running, Passed, Failed, Canceled };

enum class FindingSeverity { Info, Warning, Error, Critical };

struct CiTarget {
    CiProvider provider = CiProvider::Unknown;
    std::string pipeline_id;
    std::string job_id;
    std::string branch;
    std::string commit_sha;
    std::string pipeline_url;
};

struct CiEvidence {
    // Examples: job_log, cmake_output, ctest_output, git_status, ci_config.
    std::string source;
    std::string content;
    std::string command;
    int exit_code = -1;
    bool truncated = false;
};

struct CiDiagnosisRequest {
    CiTarget target;
    CiRunStatus observed_status = CiRunStatus::Unknown;
    std::vector<CiEvidence> evidence;
    std::size_t max_findings = 10;
};

struct CiFinding {
    std::string code;
    FindingSeverity severity = FindingSeverity::Info;
    std::string title;
    std::string root_cause;
    std::vector<std::size_t> evidence_indices;
    std::vector<std::string> suggested_actions;
    bool retryable = false;
};

struct CiDiagnosisReport {
    CiRunStatus status = CiRunStatus::Unknown;
    std::string summary;
    std::vector<CiFinding> findings;
    std::vector<std::string> next_actions;
    bool complete = false;
};

class CiDiagnosisEngine {
   public:
    virtual ~CiDiagnosisEngine() = default;

    virtual std::string Name() const = 0;

    // Diagnose must not read files, start processes, access the network, or
    // modify the repository. It only analyzes evidence supplied in request.
    virtual CiDiagnosisReport Diagnose(const CiDiagnosisRequest& request) const = 0;
};

}  // namespace devops::diagnostics
