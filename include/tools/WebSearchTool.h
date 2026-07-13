#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "tools/WebSearchProvider.h"

namespace devops::tools {

inline constexpr char kWebSearchCommand[] = "web search";
inline constexpr char kWebSearchCommandPrefix[] = "web search ";
inline constexpr char kWebSearchUsage[] = "Usage: web search <query>";

class WebSearchTool {
   public:
    WebSearchTool();

    explicit WebSearchTool(std::shared_ptr<const WebSearchProvider> provider);

    WebSearchResponse Search(const std::string& query, std::size_t max_results = 5) const;

   private:
    std::shared_ptr<const WebSearchProvider> provider_;
    std::string configuration_error_;
};

}  // namespace devops::tools
