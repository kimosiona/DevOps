#include "tools/WebSearchTool.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include "tools/BraveWebSearchProvider.h"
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

}  // namespace

WebSearchTool::WebSearchTool() {
    const std::string configured_provider = ToLower(Trim(ReadEnvironment("WEB_SEARCH_PROVIDER")));

    if (configured_provider.empty() || configured_provider == "mock") {
        provider_ = std::make_shared<MockWebSearchProvider>();
        return;
    }

    if (configured_provider == "brave") {
        const std::string api_key = ReadEnvironment("BRAVE_SEARCH_API_KEY");

        provider_ =
            std::make_shared<BraveWebSearchProvider>(api_key, std::make_shared<CurlHttpClient>(10));
        return;
    }

    configuration_error_ =
        "Unknown WEB_SEARCH_PROVIDER: " + configured_provider + ". Expected 'mock' or 'brave'.";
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
