#pragma once

#include <cmath>
#include <string>
#include <vector>

namespace market {

struct Candle {
    long long openTimeMs = 0;
    long long closeTimeMs = 0;
    double open = 0.0;
    double high = 0.0;
    double low = 0.0;
    double close = 0.0;
    double volume = 0.0;
};

struct KlineSeries {
    std::string symbol;
    std::string interval;
    std::vector<Candle> candles;

    bool isValid() const
    {
        if (symbol.empty() || candles.empty()) return false;
        long long previousCloseTime = -1;
        for (const auto& candle : candles) {
            if (candle.openTimeMs < 0 || candle.closeTimeMs < candle.openTimeMs ||
                candle.closeTimeMs <= previousCloseTime ||
                !std::isfinite(candle.open) || !std::isfinite(candle.high) ||
                !std::isfinite(candle.low) || !std::isfinite(candle.close) ||
                !std::isfinite(candle.volume) || candle.open <= 0.0 ||
                candle.high <= 0.0 || candle.low <= 0.0 || candle.close <= 0.0 ||
                candle.volume < 0.0 || candle.high < candle.low ||
                candle.high < candle.open || candle.high < candle.close ||
                candle.low > candle.open || candle.low > candle.close) return false;
            previousCloseTime = candle.closeTimeMs;
        }
        return true;
    }
};

} // namespace market
