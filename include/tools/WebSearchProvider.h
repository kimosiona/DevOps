#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace devops::tools {
struct WebSearchItem {
    std::string title;
    std::string url;
    std::string snippet;
};

struct WebSearchResponse {
    bool success = false;
    std::string provider;
    std::vector<WebSearchItem> results;
    std::string error;
};

class WebSearchProvider {
   public:
    virtual ~WebSearchProvider() = default;

    virtual std::string Name() const = 0;

    virtual WebSearchResponse Search(const std::string& query, std::size_t max_results) const = 0;
};
}  // namespace devops::tools
