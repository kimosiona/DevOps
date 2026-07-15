#include "llm/DeepSeekClient.h"

#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <utility>

namespace devops::llm {
namespace {

std::string ReadEnvironment(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? "" : value;
}

long ReadBoundedLong(const char* name, long fallback, long minimum, long maximum) {
    const std::string configured = ReadEnvironment(name);
    if (configured.empty()) {
        return fallback;
    }

    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(configured.c_str(), &end, 10);
    if (errno != 0 || end == configured.c_str() || *end != '\0' || parsed < minimum ||
        parsed > maximum) {
        return fallback;
    }
    return parsed;
}

bool IsRetryableResponse(const tools::HttpResponse& response) {
    return response.retryable || response.status_code == 429 ||
           (response.status_code >= 500 && response.status_code < 600);
}

std::string BuildHttpError(const tools::HttpResponse& response) {
    try {
        const nlohmann::json document = nlohmann::json::parse(response.body);
        if (document.contains("error") && document["error"].is_object()) {
            const auto& error = document["error"];
            const std::string message = error.value("message", std::string());
            const std::string type = error.value("type", std::string());
            if (!type.empty() && !message.empty()) {
                return "DeepSeek API failed (" + type + "): " + message;
            }
            if (!message.empty()) {
                return "DeepSeek API failed: " + message;
            }
        }
    } catch (const nlohmann::json::exception&) {
    }

    return "DeepSeek API returned HTTP status " + std::to_string(response.status_code) + ".";
}

bool AddToolDefinition(const LlmToolDefinition& tool, nlohmann::json& tools, std::string& error) {
    if (tool.name.empty()) {
        error = "LLM tool name cannot be empty.";
        return false;
    }

    try {
        const nlohmann::json parameters = nlohmann::json::parse(tool.parameters_json);
        if (!parameters.is_object()) {
            error = "LLM tool parameters must be a JSON object: " + tool.name;
            return false;
        }

        tools.push_back({
            {"type", "function"},
            {"function",
             {{"name", tool.name}, {"description", tool.description}, {"parameters", parameters}}},
        });
        return true;
    } catch (const nlohmann::json::exception&) {
        error = "LLM tool parameters are not valid JSON: " + tool.name;
        return false;
    }
}

}  // namespace

DeepSeekConfig ReadDeepSeekConfigFromEnvironment() {
    DeepSeekConfig config;
    config.api_key = ReadEnvironment("DEEPSEEK_API_KEY");

    const std::string endpoint = ReadEnvironment("DEEPSEEK_API_ENDPOINT");
    if (!endpoint.empty()) {
        config.endpoint = endpoint;
    }

    const std::string model = ReadEnvironment("DEEPSEEK_MODEL");
    if (!model.empty()) {
        config.model = model;
    }

    config.timeout_seconds =
        ReadBoundedLong("DEEPSEEK_TIMEOUT_SECONDS", config.timeout_seconds, 5, 120);
    config.retry_count = ReadBoundedLong("DEEPSEEK_RETRIES", config.retry_count, 0, 3);

    return config;
}

DeepSeekClient::DeepSeekClient(DeepSeekConfig config,
                               std::shared_ptr<const tools::HttpClient> http_client)
    : config_(std::move(config)), http_client_(std::move(http_client)) {}

std::string DeepSeekClient::Name() const {
    return "deepseek";
}

LlmResponse DeepSeekClient::Complete(const LlmRequest& request) const {
    LlmResponse response;
    response.provider = Name();

    if (config_.api_key.empty()) {
        response.error = "DEEPSEEK_API_KEY is not configured.";
        return response;
    }
    if (config_.endpoint.empty()) {
        response.error = "DEEPSEEK_API_ENDPOINT is empty.";
        return response;
    }
    if (http_client_ == nullptr) {
        response.error = "DeepSeek HTTP client is not configured.";
        return response;
    }
    if (request.messages.empty()) {
        response.error = "LLM request must contain at least one message.";
        return response;
    }

    const std::string model = request.model.empty() ? config_.model : request.model;
    if (model.empty()) {
        response.error = "DeepSeek model is empty.";
        return response;
    }

    nlohmann::json body;
    body["model"] = model;
    body["messages"] = nlohmann::json::array();
    for (const auto& message : request.messages) {
        nlohmann::json item = {
            {"role", ToString(message.role)},
            {"content", message.content},
        };
        if (!message.name.empty()) {
            item["name"] = message.name;
        }
        if (!message.tool_call_id.empty()) {
            item["tool_call_id"] = message.tool_call_id;
        }
        if (!message.tool_calls.empty()) {
            item["tool_calls"] = nlohmann::json::array();
            for (const auto& call : message.tool_calls) {
                nlohmann::json function = {
                    {"name", call.name},
                    {"arguments", call.arguments_json},
                };
                item["tool_calls"].push_back({
                    {"id", call.id},
                    {"type", "function"},
                    {"function", std::move(function)},
                });
            }
        }
        body["messages"].push_back(std::move(item));
    }

    if (!request.tools.empty()) {
        body["tools"] = nlohmann::json::array();
        for (const auto& tool : request.tools) {
            if (!AddToolDefinition(tool, body["tools"], response.error)) {
                return response;
            }
        }
        body["tool_choice"] = "auto";
    }

    const std::vector<std::string> headers = {
        "Authorization: Bearer " + config_.api_key,
        "Content-Type: application/json",
        "Accept: application/json",
    };
    std::string request_body;
    try {
        request_body = body.dump();
    } catch (const nlohmann::json::exception& exception) {
        response.error = std::string("DeepSeek request contains invalid UTF-8 text: ") +
                         exception.what();
        return response;
    }
    const tools::HttpResponse http_response =
        http_client_->Post(config_.endpoint, headers, request_body);
    tools::HttpResponse http_response;
    for (long attempt = 0; attempt <= config_.retry_count; ++attempt) {
        http_response = http_client_->Post(config_.endpoint, headers, body.dump());
        if ((http_response.transport_success && http_response.status_code >= 200 &&
             http_response.status_code < 300) ||
            !IsRetryableResponse(http_response) || attempt == config_.retry_count) {
            break;
        }

        const auto backoff = std::chrono::milliseconds(250 * (1L << attempt));
        std::this_thread::sleep_for(backoff);
    }

    if (!http_response.transport_success) {
        response.error =
            http_response.error.empty() ? "DeepSeek API request failed." : http_response.error;
        return response;
    }
    if (http_response.status_code < 200 || http_response.status_code >= 300) {
        response.error = BuildHttpError(http_response);
        return response;
    }

    try {
        const nlohmann::json document = nlohmann::json::parse(http_response.body);
        response.model = document.value("model", model);

        if (!document.contains("choices") || !document["choices"].is_array() ||
            document["choices"].empty()) {
            response.error = "DeepSeek API response is missing choices.";
            return response;
        }

        const auto& choice = document["choices"][0];
        if (!choice.is_object() || !choice.contains("message") || !choice["message"].is_object()) {
            response.error = "DeepSeek API response is missing the assistant message.";
            return response;
        }

        response.finish_reason = choice.value("finish_reason", std::string());
        const auto& message = choice["message"];
        if (message.contains("content") && message["content"].is_string()) {
            response.content = message["content"].get<std::string>();
        }

        if (message.contains("tool_calls") && message["tool_calls"].is_array()) {
            for (const auto& call : message["tool_calls"]) {
                if (!call.is_object() || !call.contains("function") ||
                    !call["function"].is_object()) {
                    continue;
                }

                const auto& function = call["function"];
                LlmToolCall parsed_call;
                parsed_call.id = call.value("id", std::string());
                parsed_call.name = function.value("name", std::string());
                parsed_call.arguments_json = function.value("arguments", std::string());
                if (!parsed_call.id.empty() && !parsed_call.name.empty()) {
                    response.tool_calls.push_back(std::move(parsed_call));
                }
            }
        }

        if (document.contains("usage") && document["usage"].is_object()) {
            const auto& usage = document["usage"];
            response.prompt_tokens = usage.value("prompt_tokens", 0);
            response.completion_tokens = usage.value("completion_tokens", 0);
            response.total_tokens = usage.value("total_tokens", 0);
        }

        if (response.content.empty() && response.tool_calls.empty()) {
            response.error = "DeepSeek API response has no content or tool calls.";
            return response;
        }

        response.success = true;
        return response;
    } catch (const nlohmann::json::exception& exception) {
        response.error = std::string("Unable to parse DeepSeek API response: ") + exception.what();
        return response;
    }
}

}  // namespace devops::llm
