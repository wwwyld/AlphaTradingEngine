#pragma once

#include "exchange/KlineCsvCache.h"
#include "research/RegimeStrategyBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace research {

class OfflineBtcusdtBacktestRunner {
public:
    static int run(std::int64_t startMs, std::int64_t requestedEndMs,
                   const std::string& directory) {
        const auto path = [&](const char* name) {
            return (std::filesystem::path(directory) / name).string();
        };
        market::KlineSeries m15, h1, h4;
        std::string error;
        if (!exchange::KlineCsvCache::load(path("BTCUSDT_15m.csv"), m15, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_1h.csv"), h1, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_4h.csv"), h4, &error)) {
            std::cerr << "[FAIL] local kline cache: " << error << "\n";
            return 3;
        }
        if (m15.symbol != "BTCUSDT" || h1.symbol != "BTCUSDT" ||
            h4.symbol != "BTCUSDT") {
            std::cerr << "[FAIL] local cache symbol mismatch\n";
            return 3;
        }

        std::ifstream input(path("funding_events.csv"));
        std::string line;
        if (!input || !std::getline(input, line) ||
            line != "timestamp_ms,mark_price_1m_open,funding_rate") {
            std::cerr << "[FAIL] local funding CSV missing or invalid header\n";
            return 4;
        }
        std::vector<FundingEvent> allFunding;
        while (std::getline(input, line)) {
            if (line.empty()) continue;
            const auto a = line.find(',');
            const auto b = a == std::string::npos ? a : line.find(',', a + 1);
            if (a == std::string::npos || b == std::string::npos ||
                line.find(',', b + 1) != std::string::npos) return 4;
            try {
                const auto ts = std::stoll(line.substr(0, a));
                const auto mark = std::stod(line.substr(a + 1, b - a - 1));
                const auto rate = std::stod(line.substr(b + 1));
                if (ts <= 0 || !std::isfinite(mark) || mark <= 0 ||
                    !std::isfinite(rate)) return 4;
                allFunding.push_back({ts, mark, rate});
            } catch (...) { return 4; }
        }
        if (allFunding.empty() || !std::is_sorted(allFunding.begin(), allFunding.end(),
            [](const FundingEvent& a, const FundingEvent& b) {
                return a.timestampMs < b.timestampMs;
            })) {
            std::cerr << "[FAIL] funding events empty or unordered\n";
            return 4;
        }

        const auto dataEnd = std::min(m15.candles.back().closeTimeMs,
                                      allFunding.back().timestampMs);
        const auto cutoff = requestedEndMs > 0 ? std::min(dataEnd, requestedEndMs) : dataEnd;
        if (cutoff <= startMs) {
            std::cerr << "[FAIL] requested range outside local data coverage\n";
            return 2;
        }
        const auto trim = [&](market::KlineSeries& series) {
            series.candles.erase(std::remove_if(series.candles.begin(), series.candles.end(),
                [&](const market::Candle& candle) {
                    return candle.closeTimeMs < startMs || candle.closeTimeMs > cutoff;
                }), series.candles.end());
        };
        trim(m15); trim(h1); trim(h4);
        if (m15.candles.size() < 2 || h1.candles.size() < 216 ||
            h4.candles.size() < 216) {
            std::cerr << "[FAIL] insufficient local bars or indicator warm-up\n";
            return 5;
        }
        std::vector<FundingEvent> funding;
        for (const auto& event : allFunding)
            if (event.timestampMs >= startMs && event.timestampMs <= cutoff)
                funding.push_back(event);
        if (funding.empty()) {
            std::cerr << "[FAIL] no local funding events in requested range\n";
            return 4;
        }

        const auto result = RegimeStrategyBacktest{}.run(m15, h1, h4, funding);
        if (!result.valid) {
            std::cerr << "[FAIL] offline backtest rejected data: " << result.error << "\n";
            return 7;
        }
        const auto& s = result.portfolio;
        std::cout << "=== BTCUSDT OFFLINE PAPER BACKTEST ===\n"
                  << "data_source: repository_local_archives\n"
                  << "start_time_ms: " << startMs << "\n"
                  << "cutoff_local_data_ms: " << cutoff << "\n"
                  << "bars_15m: " << m15.candles.size() << "\n"
                  << "bars_1h: " << h1.candles.size() << "\n"
                  << "bars_4h: " << h4.candles.size() << "\n"
                  << "funding_events: " << funding.size() << "\n"
                  << "mark_price_method: exact timestamp 1m mark-candle open proxy\n"
                  << "uptrend_bars: " << result.uptrendBars << "\n"
                  << "downtrend_bars: " << result.downtrendBars << "\n"
                  << "range_bars: " << result.rangeBars << "\n"
                  << "unknown_bars: " << result.unknownBars << "\n"
                  << "initial_equity_usdt: " << s.initialEquity << "\n"
                  << "final_equity_usdt: " << s.finalEquity << "\n"
                  << "net_return_pct: " << s.totalReturn * 100.0 << "\n"
                  << "max_drawdown_pct: " << s.maxDrawdown * 100.0 << "\n"
                  << "trades: " << s.trades << "\n"
                  << "win_rate_pct: " << s.winRate * 100.0 << "\n"
                  << "gross_pnl_usdt: " << s.grossPnl << "\n"
                  << "fees_usdt: " << s.totalFees << "\n"
                  << "funding_usdt: " << s.totalFunding << "\n";
        return 0;
    }
};

} // namespace research
