#pragma once
#include "core/Execution.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct FundingRateEvent {
    std::string symbol;
    std::int64_t fundingTimeMs = 0;
    double fundingRate = 0.0;
    double markPrice = 0.0;
};

class FuturesAPI {
public:
    FuturesAPI(std::string apiKey, std::string secretKey);

    std::string getServerTime() const;
    std::string getKlinesRaw(const std::string& symbol, const std::string& interval, int limit = 500) const;
    // Inclusive open-time range query for deterministic historical pagination.
    std::string getKlinesRangeRaw(const std::string& symbol, const std::string& interval,
                                  std::int64_t startTimeMs, std::int64_t endTimeMs,
                                  int limit = 1500) const;
    std::string getExchangeInfoRaw() const;
    std::string getMarkPriceRaw(const std::string& symbol) const;
    // Historical, settled funding events; never use a predicted/current rate as a settlement.
    std::string getFundingRateHistoryRaw(const std::string& symbol,
                                         std::int64_t startTimeMs = 0,
                                         std::int64_t endTimeMs = 0,
                                         int limit = 100) const;
    static std::optional<double> parseMarkPrice(const std::string& raw);
    static std::vector<FundingRateEvent> parseFundingRateHistory(const std::string& raw,
                                                                  const std::string& expectedSymbol);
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
