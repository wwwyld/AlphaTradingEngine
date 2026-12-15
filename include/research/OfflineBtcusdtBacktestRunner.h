#pragma once

#include "exchange/KlineCsvCache.h"
#include "market/SentimentIndex.h"
#include "research/RegimeStrategyBacktest.h"
#include "research/RegimeWalkForwardBacktest.h"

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
        if (!input || !std::getline(input, line)) {
            std::cerr << "[FAIL] local funding CSV missing or invalid header\n";
            return 4;
        }
        // Python csv.writer uses CRLF by default; strip the CR left by getline.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != "timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms") {
            std::cerr << "[FAIL] local funding CSV missing or invalid header\n";
            return 4;
        }
        std::vector<FundingEvent> allFunding;
        std::int64_t maxOffsetMs = 0;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> fields;
            std::size_t begin = 0;
            for (;;) {
                const auto comma = line.find(',', begin);
                fields.push_back(line.substr(begin, comma == std::string::npos ? comma : comma - begin));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
            if (fields.size() != 5) return 4;
            try {
                const auto ts = std::stoll(fields[0]);
                const auto sourceTs = std::stoll(fields[1]);
                const auto mark = std::stod(fields[2]);
                const auto rate = std::stod(fields[3]);
                const auto offset = std::stoll(fields[4]);
                if (ts <= 0 || sourceTs <= 0 || ts < sourceTs ||
                    ts - sourceTs != offset || offset < 0 || offset > 120000 ||
                    !std::isfinite(mark) || mark <= 0 || !std::isfinite(rate)) return 4;
                maxOffsetMs = std::max<std::int64_t>(maxOffsetMs, static_cast<std::int64_t>(offset));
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

        std::ifstream sentimentInput(path("daily_sentiment_factors.csv"));
        if (!sentimentInput || !std::getline(sentimentInput, line)) {
            std::cerr << "[FAIL] daily sentiment factor CSV missing or invalid header\\n";
            return 11;
        }
        if (!line.empty() && line.back() == '\\r') line.pop_back();
        if (line != "observed_at_ms,momentum_30d,momentum_90d,drawdown_30d,downside_vol_30d,taker_buy_ratio,funding_rate_mean,funding_events") {
            std::cerr << "[FAIL] daily sentiment factor CSV header mismatch\\n";
            return 11;
        }
        std::vector<market::SentimentFactors> sentimentFactors;
        while (std::getline(sentimentInput, line)) {
            if (!line.empty() && line.back() == '\\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> fields;
            std::size_t begin = 0;
            for (;;) {
                const auto comma = line.find(',', begin);
                fields.push_back(line.substr(begin, comma == std::string::npos ? comma : comma - begin));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
            if (fields.size() != 8) return 11;
            try {
                market::SentimentFactors factor;
                factor.observedAtMs = std::stoll(fields[0]);
                factor.momentum30d = std::stod(fields[1]);
                factor.momentum90d = std::stod(fields[2]);
                factor.drawdown30d = std::stod(fields[3]);
                factor.downsideVol30d = std::stod(fields[4]);
                factor.takerBuyRatio = std::stod(fields[5]);
                factor.fundingRate = std::stod(fields[6]);
                const auto eventCount = std::stoll(fields[7]);
                if (factor.observedAtMs <= 0 || eventCount <= 0 ||
                    !std::isfinite(factor.momentum30d) ||
                    !std::isfinite(factor.momentum90d) ||
                    !std::isfinite(factor.drawdown30d) ||
                    !std::isfinite(factor.downsideVol30d) ||
                    !std::isfinite(factor.takerBuyRatio) ||
                    !std::isfinite(factor.fundingRate) ||
                    (!sentimentFactors.empty() &&
                     factor.observedAtMs <= sentimentFactors.back().observedAtMs)) return 11;
                sentimentFactors.push_back(factor);
            } catch (...) { return 11; }
        }
        market::SentimentIndex sentimentIndex;
        std::vector<market::MarketSentiment> sentimentSeries;
        for (std::size_t i = 0; i < sentimentFactors.size(); ++i) {
            const auto value = sentimentIndex.calculate(sentimentFactors, i);
            if (value.available) sentimentSeries.push_back(value);
        }
        if (sentimentSeries.empty()) {
            std::cerr << "[FAIL] insufficient valid historical sentiment observations\\n";
            return 11;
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

        RegimeStrategyBacktestConfig matrixConfig;
        matrixConfig.useDecisionMatrix = true;
        matrixConfig.sentimentSeries = sentimentSeries;
        const auto result = RegimeStrategyBacktest{}.run(m15, h1, h4, funding, matrixConfig);
        if (!result.valid) {
            std::cerr << "[FAIL] matrix backtest rejected data: " << result.error << "\n";
            return 7;
        }
        RegimeStrategyBacktestConfig baselineConfig;
        baselineConfig.useDecisionMatrix = false;
        baselineConfig.sentimentSeries = sentimentSeries;
        const auto baseline = RegimeStrategyBacktest{}.run(m15, h1, h4, funding, baselineConfig);
        if (!baseline.valid) {
            std::cerr << "[FAIL] matrix-disabled baseline rejected data: " << baseline.error << "\n";
            return 9;
        }
        const auto& s = result.portfolio;
        const auto& b = baseline.portfolio;
        RegimeWalkForwardConfig walkConfig;
        walkConfig.base.sentimentSeries = sentimentSeries;
        const auto walkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, walkConfig);
        if (!walkForward.valid) {
            std::cerr << "[FAIL] matrix walk-forward OOS failed: "
                      << walkForward.error << "\n";
            return 8;
        }
        RegimeWalkForwardConfig baselineWalkConfig;
        baselineWalkConfig.base.useDecisionMatrix = false;
        baselineWalkConfig.base.sentimentSeries = sentimentSeries;
        const auto baselineWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, baselineWalkConfig);
        if (!baselineWalkForward.valid) {
            std::cerr << "[FAIL] baseline walk-forward OOS failed: "
                      << baselineWalkForward.error << "\n";
            return 10;
        }
        std::cout << "=== BTCUSDT OFFLINE PAPER BACKTEST ===\n"
                  << "data_source: repository_local_archives\n"
                  << "start_time_ms: " << startMs << "\n"
                  << "cutoff_local_data_ms: " << cutoff << "\n"
                  << "bars_15m: " << m15.candles.size() << "\n"
                  << "bars_1h: " << h1.candles.size() << "\n"
                  << "bars_4h: " << h4.candles.size() << "\n"
                  << "funding_events: " << funding.size() << "\n"
                  << "historical_sentiment_observations: " << sentimentSeries.size() << "\n"
                  << "sentiment_method: custom BTC five-factor rolling percentile, 90d warm-up, prior-only history\n"
                  << "mark_price_method: latest prior 1m mark-candle open proxy (max lag 120s)\n"
                  << "max_mark_price_lag_ms: " << maxOffsetMs << "\n"
                  << "uptrend_bars: " << result.uptrendBars << "\n"
                  << "downtrend_bars: " << result.downtrendBars << "\n"
                  << "range_bars: " << result.rangeBars << "\n"
                  << "unknown_bars: " << result.unknownBars << "\n"
                  << "comparison: same classifier, regimes, data, costs and portfolio constraints\n"
                  << "baseline_matrix_disabled_final_equity_usdt: " << b.finalEquity << "\n"
                  << "baseline_matrix_disabled_net_return_pct: " << b.totalReturn * 100.0 << "\n"
                  << "baseline_matrix_disabled_max_drawdown_pct: " << b.maxDrawdown * 100.0 << "\n"
                  << "baseline_matrix_disabled_trades: " << b.trades << "\n"
                  << "baseline_matrix_disabled_win_rate_pct: " << b.winRate * 100.0 << "\n"
                  << "baseline_matrix_disabled_fees_usdt: " << b.totalFees << "\n"
                  << "baseline_matrix_disabled_funding_usdt: " << b.totalFunding << "\n"
                  << "initial_equity_usdt: " << s.initialEquity << "\n"
                  << "final_equity_usdt: " << s.finalEquity << "\n"
                  << "net_return_pct: " << s.totalReturn * 100.0 << "\n"
                  << "max_drawdown_pct: " << s.maxDrawdown * 100.0 << "\n"
                  << "trades: " << s.trades << "\n"
                  << "win_rate_pct: " << s.winRate * 100.0 << "\n"
                  << "gross_pnl_usdt: " << s.grossPnl << "\n"
                  << "fees_usdt: " << s.totalFees << "\n"
                  << "funding_usdt: " << s.totalFunding << "\\n"
                  << "wfo_folds: " << walkForward.folds << "\\n"
                  << "wfo_final_equity_usdt: " << walkForward.finalEquity << "\\n"
                  << "wfo_net_return_pct: " << walkForward.totalReturn * 100.0 << "\\n"
                  << "wfo_max_fold_drawdown_pct: " << walkForward.maxFoldDrawdown * 100.0 << "\\n"
                  << "wfo_trades: " << walkForward.trades << "\\n"
                  << "wfo_win_rate_pct: " << walkForward.winRate * 100.0 << "\\n"
                  << "wfo_fees_usdt: " << walkForward.fees << "\\n"
                  << "wfo_funding_usdt: " << walkForward.funding << "\\n"
                  << "wfo_window: 6 months train / 1 month test, rolling OOS\n"
                  << "baseline_wfo_folds: " << baselineWalkForward.folds << "\n"
                  << "baseline_wfo_final_equity_usdt: " << baselineWalkForward.finalEquity << "\n"
                  << "baseline_wfo_net_return_pct: " << baselineWalkForward.totalReturn * 100.0 << "\n"
                  << "baseline_wfo_max_fold_drawdown_pct: " << baselineWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "baseline_wfo_trades: " << baselineWalkForward.trades << "\n"
                  << "baseline_wfo_fees_usdt: " << baselineWalkForward.fees << "\n"
                  << "baseline_wfo_funding_usdt: " << baselineWalkForward.funding << "\n";
        return 0;
    }
};

} // namespace research
