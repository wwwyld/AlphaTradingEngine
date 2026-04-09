#pragma once
#include <string>
#include <nlohmann/json.hpp>

class BinanceClient {
public:
    BinanceClient(const std::string& apiKey, const std::string& secretKey);

    nlohmann::json getAccountBalance();

private:
    std::string apiKey;
    std::string secretKey;

    long long getServerTime();
    std::string sign(const std::string& data);
    std::string httpGet(const std::string& url, const std::vector<std::string>& headers);
};
