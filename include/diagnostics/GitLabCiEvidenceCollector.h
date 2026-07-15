#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "diagnostics/CiDiagnosis.h"
#include "tools/HttpClient.h"

namespace devops::diagnostics {

// Configuration is read from the environment so GitLab credentials never
// enter repository files, task history, or rendered diagnosis reports.
struct GitLabCiConfig {
    std::string api_url;
    std::string project_id;
    std::string token;
    std::string authorization_header;
    long timeout_seconds = 20;
    long retry_count = 1;
};

// Reads GITLAB_API_URL, GITLAB_PROJECT_ID, and GITLAB_TOKEN. In a GitLab job,
// CI_API_V4_URL, CI_PROJECT_ID, and CI_JOB_TOKEN are safe fallbacks.
GitLabCiConfig ReadGitLabCiConfigFromEnvironment();

struct GitLabCiEvidenceRequest {
    std::string job_id;
    std::size_t max_trace_chars = 1024 * 1024;
};

struct GitLabCiEvidenceResult {
    bool success = false;
    CiDiagnosisRequest diagnosis_request;
    std::vector<std::string> warnings;
    std::string error;
};

struct GitLabFailedJobRequest {
    std::string branch;
    std::size_t max_jobs = 20;
};

struct GitLabFailedJob {
    std::string job_id;
    std::string name;
    std::string stage;
    std::string branch;
    std::string pipeline_id;
    std::string web_url;
};

struct GitLabFailedJobResult {
    bool success = false;
    GitLabFailedJob job;
    std::string error;
};

// The collector owns GitLab HTTP protocol details only. It does not diagnose
// evidence, mutate a pipeline, or make permission decisions; callers must
// perform those steps before invoking Collect.
class GitLabCiEvidenceCollector {
   public:
    GitLabCiEvidenceCollector(GitLabCiConfig config,
                              std::shared_ptr<const tools::HttpClient> http_client);

    std::string ValidateConfiguration() const;
    GitLabFailedJobResult FindLatestFailedJob(const GitLabFailedJobRequest& request = {}) const;
    GitLabCiEvidenceResult Collect(const GitLabCiEvidenceRequest& request) const;

   private:
    tools::HttpResponse GetWithRetries(const std::string& path) const;

    GitLabCiConfig config_;
    std::shared_ptr<const tools::HttpClient> http_client_;
};

}  // namespace devops::diagnostics
