#include "tools/BraveWebSearchProvider.h"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <memory>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace devops::tools {
namespace {
constexpr char kBraveSearchEndPoint[] = "https://api.search.brave.com/res/v1/web/search";

std::string UrlEncode(const std::string& value) {
    std::ostringstream output;
    output << std::uppercase << std::hex;

    for (unsigned char character : value) {
        if (std::isalnum(character) || character == '-' || character == '_' || character == '.' ||
            character == '~') {
            output << static_cast<char>(character);
        } else {
            output << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(character);
        }
    }

    return output.str();
}

std::string BuildStatusError(long status_code) {
    switch (status_code) {
        case 401:
        case 403:
            return "Brave Search authentication failed. Check BRAVE_SEARCH_API_KEY.";

        case 422:
            return "Brave Search rejected the query.";

        case 429:
            return "Brave Search rate limit exceeded.";

        default:
            return "Brave Search returned HTTP status " + std::to_string(status_code) + ".";
    }
}

}  // namespace

BraveWebSearchProvider::BraveWebSearchProvider(std::string api_key,
                                               std::shared_ptr<const HttpClient> http_client)
    : api_key_(std::move(api_key)), http_client_(std::move(http_client)) {}

std::string BraveWebSearchProvider::Name() const {
    return "brave";
}

WebSearchResponse BraveWebSearchProvider::Search(const std::string& query,
                                                 std::size_t max_results) const {
    WebSearchResponse response;
    response.provider = Name();

    if (api_key_.empty()) {
        response.error = "BRAVE_SEARCH_API_KEY is not configured.";
        return response;
    }

    if (http_client_ == nullptr) {
        response.error = "Brave Search HTTP client is not configured.";
        return response;
    }

    if (query.size() > 400) {
        response.error = "Brave Search query cannot exceed 400 characters.";
        return response;
    }

    const std::size_t request_count = std::min<std::size_t>(max_results, 20);

    std::string url = kBraveSearchEndPoint;
    url += "?q=" + UrlEncode(query);
    url += "&count=" + std::to_string(request_count);
    url += "&result_filter=web";
    url += "&safesearch=moderate";
    url += "&text_decorations=false";

    const std::vector<std::string> headers = {
        "Accept: application/json",
        "X-Subscription-Token: " + api_key_,
    };

    const HttpResponse http_response = http_client_->Get(url, headers);

    if (!http_response.transport_success) {
        response.error = http_response.error;
        return response;
    }

    if (http_response.status_code < 200 || http_response.status_code >= 300) {
        response.error = BuildStatusError(http_response.status_code);
        return response;
    }

    try {
        const nlohmann::json document = nlohmann::json::parse(http_response.body);

        if (!document.contains("web") || !document["web"].is_object() ||
            !document["web"].contains("results") || !document["web"]["results"].is_array()) {
            response.success = true;
            return response;
        }

        const auto& results = document["web"]["results"];

        for (const auto& result : results) {
            if (!result.is_object()) {
                continue;
            }

            WebSearchItem item;
            item.title = result.value("title", std::string());
            item.url = result.value("url", std::string());
            item.snippet = result.value("description", std::string());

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
        response.error = std::string("Unable to parse Brave Search response: ") + exception.what();
        return response;
    }
}

}  // namespace devops::tools
