#include "tools/HttpClient.h"

#include <curl/curl.h>

#include <cstddef>
#include <cctype>
#include <limits>
#include <mutex>
#include <string>
#include <utility>

namespace devops::tools {
namespace {
constexpr std::size_t kMaxResponseBytes = 2 * 1024 * 1024;

struct WriteContext {
    std::string body;
    bool exceeded_limit = false;
};

struct HeaderContext {
    std::vector<std::string> headers;
};

CURLcode EnsureCurlInitialized() {
    static std::once_flag flag;
    static CURLcode result = CURLE_OK;
    std::call_once(flag, [] { result = curl_global_init(CURL_GLOBAL_DEFAULT); });
    return result;
}

bool IsRetryableCurlError(CURLcode result) {
    switch (result) {
        case CURLE_OPERATION_TIMEDOUT:
        case CURLE_COULDNT_CONNECT:
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_RECV_ERROR:
        case CURLE_SEND_ERROR:
        case CURLE_GOT_NOTHING:
        case CURLE_SSL_CONNECT_ERROR:
            return true;
        default:
            return false;
    }
}

std::size_t WriteCallback(char* data, std::size_t size, std::size_t count, void* user_data) {
    auto* context = static_cast<WriteContext*>(user_data);

    if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) {
        context->exceeded_limit = true;
        return 0;
    }

    const std::size_t byte_count = size * count;

    if (byte_count > kMaxResponseBytes - context->body.size()) {
        context->exceeded_limit = true;
        return 0;
    }

    context->body.append(data, byte_count);
    return byte_count;
}

std::size_t HeaderCallback(char* data, std::size_t size, std::size_t count, void* user_data) {
    auto* context = static_cast<HeaderContext*>(user_data);
    if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) {
        return 0;
    }

    const std::size_t byte_count = size * count;
    std::string header(data, byte_count);
    while (!header.empty() && (header.back() == '\r' || header.back() == '\n')) {
        header.pop_back();
    }

    if (!header.empty()) {
        context->headers.push_back(std::move(header));
    }
    return byte_count;
}

HttpResponse PerformRequest(const std::string& url, const std::vector<std::string>& headers,
                            const std::string* request_body, long timeout_seconds) {
    HttpResponse response;

    const CURLcode initialization_result = EnsureCurlInitialized();
    if (initialization_result != CURLE_OK) {
        response.error = "Unable to initialize libcurl.";
        return response;
    }

    CURL* handle = curl_easy_init();
    if (handle == nullptr) {
        response.error = "Unable to create libcurl request.";
        return response;
    }

    curl_slist* header_list = nullptr;

    for (const auto& header : headers) {
        curl_slist* appended = curl_slist_append(header_list, header.c_str());

        if (appended == nullptr) {
            curl_slist_free_all(header_list);
            curl_easy_cleanup(handle);
            response.error = "Unable to allocate HTTP headers.";
            return response;
        }

        header_list = appended;
    }

    WriteContext write_context;
    HeaderContext header_context;

    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_HTTPHEADER, header_list);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &write_context);
    curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, HeaderCallback);
    curl_easy_setopt(handle, CURLOPT_HEADERDATA, &header_context);

    if (request_body != nullptr) {
        curl_easy_setopt(handle, CURLOPT_POST, 1L);
        curl_easy_setopt(handle, CURLOPT_POSTFIELDS, request_body->data());
        curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE, static_cast<long>(request_body->size()));
    }

    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, timeout_seconds);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "DevOps-AI-Coding-Agent/1.0");
    curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");

    const CURLcode request_result = curl_easy_perform(handle);

    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &response.status_code);

    curl_slist_free_all(header_list);
    curl_easy_cleanup(handle);

    if (write_context.exceeded_limit) {
        response.error = "HTTP response exceeded the 2 MB limit.";
        return response;
    }

    if (request_result != CURLE_OK) {
        response.retryable = IsRetryableCurlError(request_result);
        response.error = std::string("HTTP request failed: ") + curl_easy_strerror(request_result);
        return response;
    }

    response.transport_success = true;
    response.body = std::move(write_context.body);
    response.response_headers = std::move(header_context.headers);
    return response;
}

}  // namespace

CurlHttpClient::CurlHttpClient(long timeout_seconds) : timeout_seconds_(timeout_seconds) {}

HttpResponse CurlHttpClient::Get(const std::string& url,
                                 const std::vector<std::string>& headers) const {
    return PerformRequest(url, headers, nullptr, timeout_seconds_);
}

HttpResponse CurlHttpClient::Post(const std::string& url, const std::vector<std::string>& headers,
                                  const std::string& body) const {
    return PerformRequest(url, headers, &body, timeout_seconds_);
}
}  // namespace devops::tools
