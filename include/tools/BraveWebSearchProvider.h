#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "tools/HttpClient.h"
#include "tools/WebSearchProvider.h"

namespace devops::tools {

class BraveWebSearchProvider final : public WebSearchProvider {
   public:
    BraveWebSearchProvider(std::string api_key, std::shared_ptr<const HttpClient> http_client);

    std::string Name() const override;

    WebSearchResponse Search(const std::string& query, std::size_t max_results) const override;

   private:
    std::string api_key_;
    std::shared_ptr<const HttpClient> http_client_;
};

}  // namespace devops::tools
