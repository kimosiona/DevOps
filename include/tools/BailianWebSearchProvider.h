#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "tools/HttpClient.h"
#include "tools/WebSearchProvider.h"

namespace devops::tools {

class BailianWebSearchProvider final : public WebSearchProvider {
   public:
    BailianWebSearchProvider(std::string api_key, std::shared_ptr<const HttpClient> http_client,
                             std::string endpoint, std::string model,
                             std::size_t max_attempts = 2);

    std::string Name() const override;

    WebSearchResponse Search(const std::string& query, std::size_t max_results) const override;

   private:
    std::string api_key_;
    std::shared_ptr<const HttpClient> http_client_;
    std::string endpoint_;
    std::string model_;
    std::size_t max_attempts_;
};

}  // namespace devops::tools
