#include "tools/BailianWebSearchProvider.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace devops::tools {
namespace {

std::string BuildHttpError(const HttpResponse& response) {
    try {
        const nlohmann::json document = nlohmann::json::parse(response.body);
        const std::string code = document.value("code", std::string());
        const std::string message = document.value("message", std::string());

        if (!code.empty() && !message.empty()) {
            return "Bailian Web Search failed (" + code + "): " + message;
        }

        if (!message.empty()) {
            return "Bailian Web Search failed: " + message;
        }
    } catch (const nlohmann::json::exception&) {
    }

    return "Bailian Web Search returned HTTP status " + std::to_string(response.status_code) + ".";
}

bool IsRetryableResponse(const HttpResponse& response) {
    if (!response.transport_success) {
        return response.retryable;
    }

    return response.status_code == 429 || response.status_code >= 500;
}

}  // namespace

BailianWebSearchProvider::BailianWebSearchProvider(std::string api_key,
                                                   std::shared_ptr<const HttpClient> http_client,
                                                   std::string endpoint, std::string model,
                                                   std::size_t max_attempts)
    : api_key_(std::move(api_key)),
      http_client_(std::move(http_client)),
      endpoint_(std::move(endpoint)),
      model_(std::move(model)),
      max_attempts_(std::max<std::size_t>(1, max_attempts)) {}

std::string BailianWebSearchProvider::Name() const {
    return "bailian";
}

WebSearchResponse BailianWebSearchProvider::Search(const std::string& query,
                                                   std::size_t max_results) const {
    WebSearchResponse response;
    response.provider = Name();

    if (api_key_.empty()) {
        response.error = "DASHSCOPE_API_KEY is not configured.";
        return response;
    }

    if (http_client_ == nullptr) {
        response.error = "Bailian Web Search HTTP client is not configured.";
        return response;
    }

    if (endpoint_.empty()) {
        response.error = "DASHSCOPE_WEB_SEARCH_ENDPOINT is empty.";
        return response;
    }

    if (model_.empty()) {
        response.error = "DASHSCOPE_MODEL is empty.";
        return response;
    }

    nlohmann::json request_body;
    request_body["model"] = model_;
    request_body["input"]["messages"] =
        nlohmann::json::array({{{"role", "user"}, {"content", query}}});
    request_body["parameters"]["enable_search"] = true;
    request_body["parameters"]["search_options"] = {
        {"search_strategy", "turbo"},
        {"enable_source", true},
        {"forced_search", true},
    };
    request_body["parameters"]["result_format"] = "message";

    const std::vector<std::string> headers = {
        "Authorization: Bearer " + api_key_,
        "Content-Type: application/json",
        "Accept: application/json",
    };

    HttpResponse http_response;
    std::size_t attempts = 0;

    for (; attempts < max_attempts_; ++attempts) {
        http_response = http_client_->Post(endpoint_, headers, request_body.dump());

        if (!IsRetryableResponse(http_response) || attempts + 1 >= max_attempts_) {
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    if (!http_response.transport_success) {
        response.error = http_response.error;
        if (attempts > 0) {
            response.error += " (failed after " + std::to_string(attempts + 1) + " attempts).";
        }
        return response;
    }

    if (http_response.status_code < 200 || http_response.status_code >= 300) {
        response.error = BuildHttpError(http_response);
        if (attempts > 0) {
            response.error += " Failed after " + std::to_string(attempts + 1) + " attempts.";
        }
        return response;
    }

    try {
        const nlohmann::json document = nlohmann::json::parse(http_response.body);

        if (!document.contains("output") || !document["output"].is_object()) {
            response.error = "Bailian Web Search response is missing output.";
            return response;
        }

        const auto& output = document["output"];
        if (!output.contains("search_info") || !output["search_info"].is_object() ||
            !output["search_info"].contains("search_results") ||
            !output["search_info"]["search_results"].is_array()) {
            response.success = true;
            return response;
        }

        const auto& results = output["search_info"]["search_results"];
        const std::size_t request_count = std::min(max_results, results.size());

        for (const auto& result : results) {
            if (!result.is_object()) {
                continue;
            }

            WebSearchItem item;
            item.title = result.value("title", std::string());
            item.url = result.value("url", std::string());
            item.snippet = result.value("site_name", std::string());

            if (item.title.empty() || item.url.empty()) {
                continue;
            }

            response.results.push_back(std::move(item));

            if (response.results.size() >= request_count) {
                break;
            }
        }

        response.success = true;
        return response;
    } catch (const nlohmann::json::exception& exception) {
        response.error =
            std::string("Unable to parse Bailian Web Search response: ") + exception.what();
        return response;
    }
}

}  // namespace devops::tools
