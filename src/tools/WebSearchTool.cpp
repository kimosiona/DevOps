#include "tools/WebSearchTool.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include "tools/BailianWebSearchProvider.h"
#include "tools/HttpClient.h"
#include "tools/MockWebSearchProvider.h"

namespace devops::tools {
namespace {

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\n\r\f\v");

    if (begin == std::string::npos) {
        return "";
    }

    const auto end = value.find_last_not_of(" \t\n\r\f\v");

    return value.substr(begin, end - begin + 1);
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });

    return value;
}

std::string ReadEnvironment(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? "" : value;
}

long ReadBoundedLong(const char* name, long fallback, long minimum, long maximum) {
    const std::string value = Trim(ReadEnvironment(name));
    if (value.empty()) {
        return fallback;
    }

    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(value.c_str(), &end, 10);
    if (errno != 0 || end == value.c_str() || *end != '\0') {
        return fallback;
    }

    return std::clamp(parsed, minimum, maximum);
}

}  // namespace

WebSearchTool::WebSearchTool() {
    const std::string configured_provider = ToLower(Trim(ReadEnvironment("WEB_SEARCH_PROVIDER")));

    if (configured_provider.empty() || configured_provider == "mock") {
        provider_ = std::make_shared<MockWebSearchProvider>();
        return;
    }

    if (configured_provider == "bailian") {
        const std::string api_key = Trim(ReadEnvironment("DASHSCOPE_API_KEY"));
        std::string endpoint = Trim(ReadEnvironment("DASHSCOPE_WEB_SEARCH_ENDPOINT"));
        std::string model = Trim(ReadEnvironment("DASHSCOPE_MODEL"));
        const long timeout_seconds =
            ReadBoundedLong("DASHSCOPE_WEB_SEARCH_TIMEOUT_SECONDS", 45, 5, 120);
        const long retry_count = ReadBoundedLong("DASHSCOPE_WEB_SEARCH_RETRIES", 1, 0, 3);

        if (endpoint.empty()) {
            endpoint =
                "https://dashscope.aliyuncs.com/api/v1/services/aigc/"
                "text-generation/generation";
        }

        if (model.empty()) {
            model = "qwen-plus";
        }

        provider_ = std::make_shared<BailianWebSearchProvider>(
            api_key, std::make_shared<CurlHttpClient>(timeout_seconds), endpoint, model,
            static_cast<std::size_t>(retry_count + 1));
        return;
    }

    configuration_error_ =
        "Unknown WEB_SEARCH_PROVIDER: " + configured_provider + ". Expected 'mock' or 'bailian'.";
}

WebSearchTool::WebSearchTool(std::shared_ptr<const WebSearchProvider> provider)
    : provider_(std::move(provider)) {
    if (provider_ == nullptr) {
        configuration_error_ = "Web Search provider cannot be null.";
    }
}

WebSearchResponse WebSearchTool::Search(const std::string& query, std::size_t max_results) const {
    WebSearchResponse response;

    const std::string trimmed_query = Trim(query);

    if (trimmed_query.empty()) {
        response.error = "Web Search query is empty.";
        return response;
    }

    if (max_results == 0) {
        response.error = "Web search max_results must be greater than zero.";
        return response;
    }

    if (!configuration_error_.empty()) {
        response.error = configuration_error_;
        return response;
    }

    if (provider_ == nullptr) {
        response.error = "Web Search provider is unavailable.";
        return response;
    }

    response = provider_->Search(trimmed_query, max_results);

    if (response.provider.empty()) {
        response.provider = provider_->Name();
    }

    return response;
}

}  // namespace devops::tools
