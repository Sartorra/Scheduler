#pragma once

#include <string>

namespace scheduler::net {

struct HttpsResponse {
    long status_code = 0;
    std::string body;
    std::string error;

    bool ok() const {
        return error.empty() && status_code >= 200 && status_code < 300;
    }
};

struct HttpsOptions {
    long connection_timeout_sec = 10L;
    long request_timeout_sec = 20L;

    std::string bearer_token;
};

class HttpsClient {
    public:
        HttpsClient() = default;
        ~HttpsClient() = default;

        HttpsResponse request(
            const std::string& method,
            const std::string& url,
            const std::string& json_body = {},
            const HttpsOptions& options = {}
        ) const;

        HttpsResponse get(
            const std::string& url,
            const HttpsOptions& options = {}
        ) const;

        HttpsResponse post_json(
            const std::string& url,
            const std::string& json_body,
            const HttpsOptions& options = {}
        ) const;

        HttpsResponse put_json(
            const std::string& url,
            const std::string& json_body,
            const HttpsOptions& options = {}
        ) const;

    private:
        HttpsResponse send(
            const std::string& method,
            const std::string& url,
            const std::string& body,
            bool is_json,
            const HttpsOptions& opts
        ) const;
};

}