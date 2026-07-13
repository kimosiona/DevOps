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

class WebSearchTool {
   public:
    WebSearchResponse Search(const std::string& query, std::size_t max_results = 5) const;
};

}  // namespace devops::tools
