#pragma once

#include <memory>
#include <string>

#include "llm/LlmClient.h"
#include "tools/HttpClient.h"

namespace devops::llm {

struct DeepSeekConfig {
    std::string api_key;
    std::string endpoint = "https://api.deepseek.com/chat/completions";
    std::string model = "deepseek-chat";
};

// Reads DEEPSEEK_API_KEY, DEEPSEEK_API_ENDPOINT, and DEEPSEEK_MODEL.  Secrets
// remain outside the repository and are never written to logs or responses.
DeepSeekConfig ReadDeepSeekConfigFromEnvironment();

class DeepSeekClient final : public LlmClient {
   public:
    DeepSeekClient(DeepSeekConfig config, std::shared_ptr<const tools::HttpClient> http_client);

    std::string Name() const override;
    LlmResponse Complete(const LlmRequest& request) const override;

   private:
    DeepSeekConfig config_;
    std::shared_ptr<const tools::HttpClient> http_client_;
};

}  // namespace devops::llm
