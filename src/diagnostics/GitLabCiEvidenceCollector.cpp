#include "diagnostics/GitLabCiEvidenceCollector.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace devops::diagnostics {
namespace {

std::string ReadEnvironment(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? "" : value;
}

long ReadBoundedLong(const char* name, long fallback, long minimum, long maximum) {
    const std::string configured = ReadEnvironment(name);
    if (configured.empty()) {
        return fallback;
    }

    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(configured.c_str(), &end, 10);
    if (errno != 0 || end == configured.c_str() || *end != '\0' || parsed < minimum ||
        parsed > maximum) {
        return fallback;
    }
    return parsed;
}

std::string TrimTrailingSlashes(std::string value) {
    while (!value.empty() && value.back() == '/') {
        value.pop_back();
    }
    return value;
}

bool IsHttpUrl(const std::string& value) {
    return value.rfind("https://", 0) == 0 || value.rfind("http://", 0) == 0;
}

bool IsRetryableResponse(const tools::HttpResponse& response) {
    return response.retryable || response.status_code == 429 ||
           (response.status_code >= 500 && response.status_code < 600);
}

std::string PercentEncode(const std::string& value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string encoded;
    for (const unsigned char character : value) {
        const bool unreserved = (character >= 'a' && character <= 'z') ||
                                (character >= 'A' && character <= 'Z') ||
                                (character >= '0' && character <= '9') || character == '-' ||
                                character == '_' || character == '.' || character == '~';
        if (unreserved) {
            encoded.push_back(static_cast<char>(character));
            continue;
        }
        encoded.push_back('%');
        encoded.push_back(kHex[(character >> 4) & 0x0F]);
        encoded.push_back(kHex[character & 0x0F]);
    }
    return encoded;
}

CiRunStatus ParseStatus(const std::string& status) {
    if (status == "created" || status == "waiting_for_resource" || status == "pending" ||
        status == "preparing") {
        return CiRunStatus::Pending;
    }
    if (status == "running") {
        return CiRunStatus::Running;
    }
    if (status == "success" || status == "passed" || status == "skipped") {
        return CiRunStatus::Passed;
    }
    if (status == "failed") {
        return CiRunStatus::Failed;
    }
    if (status == "canceled" || status == "cancelled") {
        return CiRunStatus::Canceled;
    }
    return CiRunStatus::Unknown;
}

std::string BuildRequestError(const std::string& label, const tools::HttpResponse& response) {
    if (!response.transport_success) {
        return "GitLab " + label + " request failed: " +
               (response.error.empty() ? "transport failure." : response.error);
    }
    return "GitLab " + label + " request returned HTTP " + std::to_string(response.status_code) +
           ".";
}

std::string BuildParseError(const std::string& label, const nlohmann::json::exception& exception) {
    return "GitLab " + label + " response was not valid JSON: " + exception.what();
}

bool IsSuccessful(const tools::HttpResponse& response) {
    return response.transport_success && response.status_code >= 200 && response.status_code < 300;
}

std::string JsonIdentifier(const nlohmann::json& object, const char* key,
                           const std::string& fallback = "") {
    if (!object.contains(key)) {
        return fallback;
    }

    const auto& value = object[key];
    if (value.is_string()) {
        return value.get<std::string>();
    }
    if (value.is_number_integer()) {
        return std::to_string(value.get<long long>());
    }
    return fallback;
}

}  // namespace

GitLabCiConfig ReadGitLabCiConfigFromEnvironment() {
    GitLabCiConfig config;
    config.api_url = ReadEnvironment("GITLAB_API_URL");
    if (config.api_url.empty()) {
        config.api_url = ReadEnvironment("CI_API_V4_URL");
    }
    config.api_url = TrimTrailingSlashes(config.api_url);

    config.project_id = ReadEnvironment("GITLAB_PROJECT_ID");
    if (config.project_id.empty()) {
        config.project_id = ReadEnvironment("CI_PROJECT_ID");
    }

    config.token = ReadEnvironment("GITLAB_TOKEN");
    if (!config.token.empty()) {
        config.authorization_header = "PRIVATE-TOKEN";
    } else {
        config.token = ReadEnvironment("CI_JOB_TOKEN");
        if (!config.token.empty()) {
            config.authorization_header = "JOB-TOKEN";
        }
    }

    config.timeout_seconds =
        ReadBoundedLong("GITLAB_CI_TIMEOUT_SECONDS", config.timeout_seconds, 5, 120);
    config.retry_count = ReadBoundedLong("GITLAB_CI_RETRIES", config.retry_count, 0, 3);
    return config;
}

GitLabCiEvidenceCollector::GitLabCiEvidenceCollector(
    GitLabCiConfig config, std::shared_ptr<const tools::HttpClient> http_client)
    : config_(std::move(config)), http_client_(std::move(http_client)) {}

std::string GitLabCiEvidenceCollector::ValidateConfiguration() const {
    if (!IsHttpUrl(config_.api_url)) {
        return "Set GITLAB_API_URL (or CI_API_V4_URL) to an http(s) GitLab API v4 URL.";
    }
    if (config_.project_id.empty()) {
        return "Set GITLAB_PROJECT_ID (or CI_PROJECT_ID).";
    }
    if (config_.token.empty() || config_.authorization_header.empty()) {
        return "Set GITLAB_TOKEN, or run inside GitLab CI with CI_JOB_TOKEN available.";
    }
    if (http_client_ == nullptr) {
        return "GitLab HTTP client is not configured.";
    }
    return "";
}

tools::HttpResponse GitLabCiEvidenceCollector::GetWithRetries(const std::string& path) const {
    const std::vector<std::string> headers = {
        config_.authorization_header + ": " + config_.token,
        "Accept: application/json",
    };

    tools::HttpResponse response;
    const std::string url = config_.api_url + path;
    for (long attempt = 0; attempt <= config_.retry_count; ++attempt) {
        response = http_client_->Get(url, headers);
        if (IsSuccessful(response) || !IsRetryableResponse(response) ||
            attempt == config_.retry_count) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250 * (1L << attempt)));
    }
    return response;
}

GitLabFailedJobResult GitLabCiEvidenceCollector::FindLatestFailedJob(
    const GitLabFailedJobRequest& request) const {
    GitLabFailedJobResult result;
    const std::string configuration_error = ValidateConfiguration();
    if (!configuration_error.empty()) {
        result.error = configuration_error;
        return result;
    }

    const std::size_t max_jobs = std::clamp<std::size_t>(request.max_jobs, 1, 100);
    const std::string path = "/projects/" + PercentEncode(config_.project_id) +
                             "/jobs?scope%5B%5D=failed&per_page=" + std::to_string(max_jobs);
    const auto response = GetWithRetries(path);
    if (!IsSuccessful(response)) {
        result.error = BuildRequestError("failed jobs", response);
        return result;
    }

    try {
        const nlohmann::json document = nlohmann::json::parse(response.body);
        if (!document.is_array()) {
            result.error = "GitLab failed jobs response is not a JSON array.";
            return result;
        }

        for (const auto& job : document) {
            if (!job.is_object() || job.value("status", std::string()) != "failed" ||
                job.value("allow_failure", false)) {
                continue;
            }
            const std::string branch = job.value("ref", std::string());
            if (!request.branch.empty() && branch != request.branch) {
                continue;
            }

            result.job.job_id = JsonIdentifier(job, "id");
            if (result.job.job_id.empty()) {
                continue;
            }
            result.job.name = job.value("name", std::string());
            result.job.stage = job.value("stage", std::string());
            result.job.branch = branch;
            result.job.web_url = job.value("web_url", std::string());
            if (job.contains("pipeline") && job["pipeline"].is_object()) {
                result.job.pipeline_id = JsonIdentifier(job["pipeline"], "id");
            }
            result.success = true;
            return result;
        }
    } catch (const nlohmann::json::exception& exception) {
        result.error = BuildParseError("failed jobs", exception);
        return result;
    }

    result.error = "No non-allowed failed GitLab job was found";
    if (!request.branch.empty()) {
        result.error += " for branch '" + request.branch + "'";
    }
    result.error += ".";
    return result;
}

GitLabCiEvidenceResult GitLabCiEvidenceCollector::Collect(
    const GitLabCiEvidenceRequest& request) const {
    GitLabCiEvidenceResult result;
    const std::string configuration_error = ValidateConfiguration();
    if (!configuration_error.empty()) {
        result.error = configuration_error;
        return result;
    }
    if (request.job_id.empty()) {
        result.error = "GitLab job ID cannot be empty.";
        return result;
    }

    const std::string project = PercentEncode(config_.project_id);
    const std::string job = PercentEncode(request.job_id);
    const std::string job_path = "/projects/" + project + "/jobs/" + job;
    const auto job_response = GetWithRetries(job_path);
    if (!IsSuccessful(job_response)) {
        result.error = BuildRequestError("job metadata", job_response);
        return result;
    }

    nlohmann::json job_document;
    try {
        job_document = nlohmann::json::parse(job_response.body);
        if (!job_document.is_object()) {
            result.error = "GitLab job metadata response is not a JSON object.";
            return result;
        }
    } catch (const nlohmann::json::exception& exception) {
        result.error = BuildParseError("job metadata", exception);
        return result;
    }

    CiDiagnosisRequest diagnosis_request;
    diagnosis_request.target.provider = CiProvider::GitLab;
    diagnosis_request.target.job_id = JsonIdentifier(job_document, "id", request.job_id);
    diagnosis_request.target.branch = job_document.value("ref", std::string());
    diagnosis_request.observed_status = ParseStatus(job_document.value("status", std::string()));

    if (job_document.contains("commit") && job_document["commit"].is_object()) {
        diagnosis_request.target.commit_sha = job_document["commit"].value("id", std::string());
    }
    if (job_document.contains("pipeline") && job_document["pipeline"].is_object()) {
        const auto& pipeline = job_document["pipeline"];
        diagnosis_request.target.pipeline_id = JsonIdentifier(pipeline, "id");
    }
    diagnosis_request.evidence.push_back(
        {"gitlab_job_metadata", job_response.body, "GET " + job_path, -1, false});

    const std::string trace_path = job_path + "/trace";
    const auto trace_response = GetWithRetries(trace_path);
    if (IsSuccessful(trace_response)) {
        const bool trace_truncated = trace_response.body.size() > request.max_trace_chars;
        const std::string trace =
            trace_truncated
                ? trace_response.body.substr(trace_response.body.size() - request.max_trace_chars)
                : trace_response.body;
        diagnosis_request.evidence.push_back(
            {"gitlab_job_trace", trace, "GET " + trace_path, -1, trace_truncated});
    } else {
        result.warnings.push_back(BuildRequestError("job trace", trace_response));
        diagnosis_request.evidence.push_back({"gitlab_job_trace",
                                              "Trace collection was unavailable.",
                                              "GET " + trace_path, -1, true});
    }

    if (!diagnosis_request.target.pipeline_id.empty()) {
        const std::string pipeline_path = "/projects/" + project + "/pipelines/" +
                                          PercentEncode(diagnosis_request.target.pipeline_id);
        const auto pipeline_response = GetWithRetries(pipeline_path);
        if (IsSuccessful(pipeline_response)) {
            diagnosis_request.evidence.push_back({"gitlab_pipeline_metadata",
                                                  pipeline_response.body, "GET " + pipeline_path,
                                                  -1, false});
            try {
                const nlohmann::json pipeline_document =
                    nlohmann::json::parse(pipeline_response.body);
                if (pipeline_document.is_object()) {
                    const std::string pipeline_url =
                        pipeline_document.value("web_url", std::string());
                    if (!pipeline_url.empty()) {
                        diagnosis_request.target.pipeline_url = pipeline_url;
                    }
                }
            } catch (const nlohmann::json::exception&) {
                result.warnings.push_back("GitLab pipeline metadata was not valid JSON.");
                diagnosis_request.evidence.back().truncated = true;
            }
        } else {
            result.warnings.push_back(BuildRequestError("pipeline metadata", pipeline_response));
            diagnosis_request.evidence.push_back({"gitlab_pipeline_metadata",
                                                  "Pipeline metadata collection was unavailable.",
                                                  "GET " + pipeline_path, -1, true});
        }
    } else {
        result.warnings.push_back("GitLab job metadata did not include a pipeline ID.");
        diagnosis_request.evidence.push_back({"gitlab_pipeline_metadata",
                                              "Pipeline metadata collection was unavailable.", "",
                                              -1, true});
    }

    result.success = true;
    result.diagnosis_request = std::move(diagnosis_request);
    return result;
}

}  // namespace devops::diagnostics
