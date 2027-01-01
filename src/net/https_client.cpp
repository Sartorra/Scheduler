// This is really just a curl wrapper :P
#include "https_client.h"

#include <curl/curl.h>

namespace scheduler::net {
namespace {

// Names this device in the account's list of sessions.
#if defined(__ANDROID__)
constexpr const char* kUserAgent = "Scheduler (Android)";
#elif defined(_WIN32)
constexpr const char* kUserAgent = "Scheduler (Windows)";
#else
constexpr const char* kUserAgent = "Scheduler";
#endif

size_t append_body(void* chunk, size_t unit_size, size_t unit_count, void* output) {
    if(!chunk || !output) {
        return 0;
    }

    const size_t total_bytes = unit_size * unit_count;
    auto* out = static_cast<std::string*>(output);
    out->append(static_cast<const char*>(chunk), total_bytes);
    return total_bytes;
}

curl_slist* build_headers(bool is_json, const std::string& bearer_token) {
    curl_slist* headers = curl_slist_append(nullptr, "Accept: application/json");

    if(is_json) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
    }

    if(!bearer_token.empty()) {
        std::string auth = "Authorization: Bearer " + bearer_token;
        headers = curl_slist_append(headers, auth.c_str());
    }

    return headers;
}

void configure_handle(
    CURL* curl,
    const std::string& method,
    const std::string& url,
    const std::string& body,
    curl_slist* headers,
    const HttpsOptions& opts,
    std::string& out_body) 
{
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out_body);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, opts.connection_timeout_sec);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);

    if(method == "GET") {
        return;
    }

    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
}

bool has_supported_scheme(const std::string& url) {
    return url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0;
}
}

HttpsResponse HttpsClient::send(
    const std::string& method,
    const std::string& url,
    const std::string& body,
    bool is_json,
    const HttpsOptions& opts) const
{
    HttpsResponse response;

    if(!has_supported_scheme(url)) {
        response.error = "URL must start with http:// or https://";
        return response;
    }

    CURL* curl = curl_easy_init();
    if(!curl) {
        response.error = "curl_easy_init failed.";
        return response;
    }

    curl_slist* headers = build_headers(is_json, opts.bearer_token);
    configure_handle(curl, method, url, body, headers, opts, response.body);

    const CURLcode responseCode = curl_easy_perform(curl);
    if(responseCode != CURLE_OK) {
        response.error = curl_easy_strerror(responseCode);
    } else {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status_code);
    }

    // Cleanup any curl handle.
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    return response;
}

HttpsResponse HttpsClient::get(const std::string &url, const HttpsOptions &options) const {
    return send("GET", url, {}, false, options);
}

HttpsResponse HttpsClient::post_json(const std::string &url, const std::string &json_body, const HttpsOptions &options) const {
    return send("POST", url, json_body, true, options);
}

HttpsResponse HttpsClient::put_json(const std::string &url, const std::string &json_body, const HttpsOptions &options) const {
    return send("PUT", url, json_body, true, options);
}
}