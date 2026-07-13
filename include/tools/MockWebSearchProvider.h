#pragma once

#include <cstddef>
#include <string>

#include "tools/WebSearchProvider.h"

namespace devops::tools {
class MockWebSearchProvider final : public WebSearchProvider {
   public:
    std::string Name() const override;

    WebSearchResponse Search(const std::string& query, std::size_t max_results) const override;
};

}  // namespace devops::tools
