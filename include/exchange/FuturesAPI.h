#pragma once
#include "core/Execution.h"
#include <string>

class FuturesAPI {
public:
    FuturesAPI(std::string apiKey, std::string secretKey);

    std::string getServerTime() const;
    std::string getAccountSnapshot() const;
    std::string getOrderRaw(const std::string& symbol, long long orderId) const;
    ExchangeOrderReport parseOrderReport(const std::string& raw) const;

    std::string startUserDataStream() const;
    bool keepAliveListenKey(const std::string& listenKey) const;

private:
    std::string apiKey;
    std::string secretKey;
};
