#pragma once
#include <string>

class BinanceClient {
public:
    BinanceClient(const std::string& apiKey, const std::string& secretKey);

    std::string getAccountBalance();

private:
    std::string apiKey;
    std::string secretKey;

    long long getServerTime();
    std::string sign(const std::string& data);
};
