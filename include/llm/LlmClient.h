#pragma once

#include <string>
#include <vector>

namespace devops::llm {

enum class LlmRole { System, User, Assistant, Tool };

struct LlmToolCall {
    std::string id;
    std::string name;
    std::string arguments_json;
};

struct LlmMessage {
    LlmRole role = LlmRole::User;
    std::string content;
    std::string name;
    std::string tool_call_id;
    std::vector<LlmToolCall> tool_calls;
};

// `parameters_json` must be a JSON Schema object.  Keeping it as text means
// the provider-neutral interface does not expose a JSON library to callers.
struct LlmToolDefinition {
    std::string name;
    std::string description;
    std::string parameters_json;
};

struct LlmRequest {
    std::string model;
    std::vector<LlmMessage> messages;
    std::vector<LlmToolDefinition> tools;
};

struct LlmResponse {
    bool success = false;
    std::string provider;
    std::string model;
    std::string content;
    std::string finish_reason;
    std::vector<LlmToolCall> tool_calls;
    int prompt_tokens = 0;
    int completion_tokens = 0;
    int total_tokens = 0;
    std::string error;
};

class LlmClient {
   public:
    virtual ~LlmClient() = default;

    virtual std::string Name() const = 0;
    virtual LlmResponse Complete(const LlmRequest& request) const = 0;
};

std::string ToString(LlmRole role);

}  // namespace devops::llm
