#pragma once
#include "core/IMarketDataSource.h"
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

class BinanceMultiTimeframeMarketDataSource final : public IMarketDataSource {
public:
    explicit BinanceMultiTimeframeMarketDataSource(
        std::string symbol = "BTCUSDT",
        std::chrono::milliseconds pollInterval = std::chrono::seconds(15));
    bool start() override;
    std::optional<MarketData> next() override;
    std::string lastError() const override;

    static bool parseKlines(const std::string& json, std::vector<Candle>& candles,
                            std::string& error);
    static bool hasRecentClosedCandle(const std::vector<Candle>& candles,
                                      std::int64_t nowMs, std::int64_t intervalMs,
                                      std::int64_t graceMs = 30000);
private:
    bool fetchInterval(const std::string& interval, std::vector<Candle>& candles);
    std::string symbol_;
    std::chrono::milliseconds pollInterval_;
    std::chrono::steady_clock::time_point lastPoll_;
    bool started_ = false;
    bool firstPoll_ = true;
    std::string error_;
};
