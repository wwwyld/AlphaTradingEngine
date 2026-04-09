#include "exchange/BinanceClient.h"
#include <curl/curl.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <iostream>
#include <sstream>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

static size_t WriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
    ((std::string*)userp)->append((char*)contents, size * nmemb);
    return size * nmemb;
}

BinanceClient::BinanceClient(const std::string& apiKey, const std::string& secretKey)
    : apiKey(apiKey), secretKey(secretKey) {}

long long BinanceClient::getServerTime() {
    CURL* curl = curl_easy_init();
    std::string buffer;

    curl_easy_setopt(curl, CURLOPT_URL, "https://api.binance.com/api/v3/time");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);

    curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    auto j = json::parse(buffer);
    return j["serverTime"].get<long long>();
}

std::string BinanceClient::sign(const std::string& data) {
    unsigned char* digest;
    digest = HMAC(EVP_sha256(),
                  secretKey.c_str(), secretKey.length(),
                  (unsigned char*)data.c_str(), data.length(),
                  NULL, NULL);

    std::ostringstream oss;
    for(int i = 0; i < 32; i++) {
        oss << std::hex << std::setw(2) << std::setfill('0') << (int)digest[i];
    }
    return oss.str();
}

nlohmann::json BinanceClient::getAccountBalance() {
    long long ts = getServerTime();

    std::string query = "timestamp=" + std::to_string(ts);
    std::string signature = sign(query);

    std::string url = "https://api.binance.com/api/v3/account?" + query + "&signature=" + signature;

    CURL* curl = curl_easy_init();
    std::string buffer;

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, ("X-MBX-APIKEY: " + apiKey).c_str());

    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);

    curl_easy_perform(curl);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (buffer.empty()) {
    std::cerr << "Empty response from Binance" << std::endl;
    return json();
}

json j;
try {
    j = json::parse(buffer);
} catch (...) {
    std::cerr << "JSON parse failed: " << buffer << std::endl;
    return json();
}
return j;
}


