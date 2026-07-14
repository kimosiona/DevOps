#include "llm/LlmClient.h"

namespace devops::llm {

std::string ToString(LlmRole role) {
    switch (role) {
        case LlmRole::System:
            return "system";
        case LlmRole::User:
            return "user";
        case LlmRole::Assistant:
            return "assistant";
        case LlmRole::Tool:
            return "tool";
    }

    return "user";
}

}  // namespace devops::llm
