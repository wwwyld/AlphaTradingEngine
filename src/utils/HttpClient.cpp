#include "utils/HttpClient.h"
#include <curl/curl.h>

namespace {
size_t writeCallback(void* contents, size_t size, size_t nmemb, void* userp) {
    auto* output = static_cast<std::string*>(userp);
    const size_t bytes = size * nmemb;
    // Bound response memory use; oversized responses are rejected by returning a short write.
    constexpr size_t kMaxResponseBytes = 10 * 1024 * 1024;
    if (bytes > kMaxResponseBytes - output->size()) return 0;
    output->append(static_cast<char*>(contents), bytes);
    return bytes;
}
}

std::string HttpClient::request(const std::string& method,
                                const std::string& url,
                                const std::string& body,
                                const std::vector<std::string>& headers) {
    CURL* curl = curl_easy_init();
    if (!curl) return {};

    std::string response;
    struct curl_slist* curlHeaders = nullptr;
    for (const auto& h : headers) curlHeaders = curl_slist_append(curlHeaders, h.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, curlHeaders);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 10000L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);

    if (method == "POST") {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    } else if (method == "PUT") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    }

    const auto rc = curl_easy_perform(curl);
    long statusCode = 0;
    if (rc == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
    if (rc != CURLE_OK || statusCode < 200 || statusCode >= 300) response.clear();

    curl_slist_free_all(curlHeaders);
    curl_easy_cleanup(curl);
    return response;
}

std::string HttpClient::get(const std::string& url, const std::vector<std::string>& headers) {
    return request("GET", url, "", headers);
}

std::string HttpClient::post(const std::string& url,
                             const std::string& body,
                             const std::vector<std::string>& headers) {
    return request("POST", url, body, headers);
}

std::string HttpClient::put(const std::string& url,
                            const std::string& body,
                            const std::vector<std::string>& headers) {
    return request("PUT", url, body, headers);
}
