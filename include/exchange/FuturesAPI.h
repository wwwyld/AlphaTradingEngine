#pragma once
#include "core/Execution.h"
#include <optional>
#include <string>

class FuturesAPI {
public:
    FuturesAPI(std::string apiKey, std::string secretKey);

    std::string getServerTime() const;
    std::string getKlinesRaw(const std::string& symbol, const std::string& interval, int limit = 500) const;
    std::string getExchangeInfoRaw() const;
    std::string getMarkPriceRaw(const std::string& symbol) const;
    static std::optional<double> parseMarkPrice(const std::string& raw);
    std::string getAccountSnapshot() const;
    std::string getOrderRaw(const std::string& symbol, long long orderId) const;
    std::string placeMarketOrderRaw(const std::string& symbol, const std::string& side, double qty, const std::string& clientOrderId = "") const;
    bool validateOrderParams(const std::string& symbol, const std::string& side, double qty, std::string& reason) const;
    ExchangeOrderReport parseOrderReport(const std::string& raw) const;

    std::string startUserDataStream() const;
    bool keepAliveListenKey(const std::string& listenKey) const;

private:
    std::string apiKey;
    std::string secretKey;
};
