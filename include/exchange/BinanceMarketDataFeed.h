#pragma once

#include "exchange/FuturesAPI.h"
#include "exchange/KlineParser.h"
#include "utils/SimpleJson.h"

#include <cstdint>
#include <string>

namespace exchange {

struct BinanceMarketSnapshot {
    std::int64_t serverTimeMs = 0;
    double markPrice = 0.0;
    market::KlineSeries m15;
    market::KlineSeries h1;
    market::KlineSeries h4;

    bool isValid() const {
        return serverTimeMs > 0 && markPrice > 0.0 &&
               m15.isValid() && h1.isValid() && h4.isValid();
    }
};

class BinanceMarketDataFeed {
public:
    explicit BinanceMarketDataFeed(const FuturesAPI& api) : api_(api) {}

    bool fetchClosedSnapshot(BinanceMarketSnapshot& snapshot,
                             std::string& reason,
                             const std::string& symbol = "BTCUSDT",
                             int limit = 500) const {
        snapshot = BinanceMarketSnapshot{};
        if (symbol != "BTCUSDT" || limit < 100 || limit > 1500) {
            reason = "unsupported symbol or kline limit";
            return false;
        }

        const auto serverRaw = api_.getServerTime();
        const auto serverTime = SimpleJson::extractInt64(serverRaw, "serverTime");
        if (!serverTime || *serverTime <= 0) {
            reason = "Binance server time unavailable";
            return false;
        }

        auto raw15 = api_.getKlinesRaw(symbol, "15m", limit);
        auto raw1h = api_.getKlinesRaw(symbol, "1h", limit);
        auto raw4h = api_.getKlinesRaw(symbol, "4h", limit);
        if (raw15.empty() || raw1h.empty() || raw4h.empty()) {
            reason = "one or more Binance kline requests failed";
            return false;
        }

        snapshot.serverTimeMs = *serverTime;
        snapshot.m15 = retainClosedKlines(parseBinanceKlines(symbol, "15m", raw15), *serverTime);
        snapshot.h1 = retainClosedKlines(parseBinanceKlines(symbol, "1h", raw1h), *serverTime);
        snapshot.h4 = retainClosedKlines(parseBinanceKlines(symbol, "4h", raw4h), *serverTime);

        const auto fresh = [&](const market::KlineSeries& series) {
            const auto intervalMs = klineIntervalDurationMs(series.interval);
            if (intervalMs <= 0 || !series.isValid()) return false;
            const auto age = *serverTime - series.candles.back().closeTimeMs;
            return age >= 0 && age <= intervalMs + 60000;
        };
        if (!fresh(snapshot.m15) || !fresh(snapshot.h1) || !fresh(snapshot.h4)) {
            reason = "closed kline data is missing or stale";
            snapshot = BinanceMarketSnapshot{};
            return false;
        }

        const auto markRaw = api_.getMarkPriceRaw(symbol);
        const auto mark = FuturesAPI::parseMarkPrice(markRaw);
        if (!mark) {
            reason = "Binance mark price unavailable or invalid";
            snapshot = BinanceMarketSnapshot{};
            return false;
        }
        snapshot.markPrice = *mark;
        if (!snapshot.isValid()) {
            reason = "market snapshot validation failed";
            snapshot = BinanceMarketSnapshot{};
            return false;
        }
        reason = "ok";
        return true;
    }

private:
    const FuturesAPI& api_;
};

} // namespace exchange
