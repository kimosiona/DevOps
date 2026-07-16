#pragma once

#include <string>
#include <vector>

namespace devops::tools {
struct HttpResponse {
    bool transport_success = false;
    bool retryable = false;
    long status_code = 0;
    std::string body;
    std::string error;
    std::vector<std::string> response_headers;
};

class HttpClient {
   public:
    virtual ~HttpClient() = default;

    virtual HttpResponse Get(const std::string& url,
                             const std::vector<std::string>& headers) const = 0;

    virtual HttpResponse Post(const std::string& url, const std::vector<std::string>& headers,
                              const std::string& body) const = 0;
};

class CurlHttpClient final : public HttpClient {
   public:
    explicit CurlHttpClient(long timeout_seconds = 10);

    HttpResponse Get(const std::string& url,
                     const std::vector<std::string>& headers) const override;

    HttpResponse Post(const std::string& url, const std::vector<std::string>& headers,
                      const std::string& body) const override;

   private:
    long timeout_seconds_;
};

}  // namespace devops::tools
