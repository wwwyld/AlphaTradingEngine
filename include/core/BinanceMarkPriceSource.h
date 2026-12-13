#pragma once

#include "core/IMarketDataSource.h"
#include <chrono>
#include <cstdint>
#include <string>

class BinanceMarkPriceSource final : public IMarketDataSource {
public:
    explicit BinanceMarkPriceSource(
        std::string symbol = "BTCUSDT",
        std::chrono::milliseconds pollInterval = std::chrono::milliseconds(1000));

    bool start() override;
    std::optional<MarketData> next() override;
    std::string lastError() const override;

    static bool isFreshTimestamp(const std::string& timestamp,
                                 std::int64_t nowEpochSeconds,
                                 std::int64_t maxAgeSeconds = 10);
    static bool parseResponse(const std::string& json,
                              const std::string& expectedSymbol,
                              MarketData& output,
                              std::string& error);

private:
    std::string symbol_;
    std::chrono::milliseconds pollInterval_;
    std::chrono::steady_clock::time_point lastPoll_;
    bool started_ = false;
    bool firstPoll_ = true;
    std::string error_;
};
