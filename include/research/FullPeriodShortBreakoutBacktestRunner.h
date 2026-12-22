#pragma once

#include "exchange/KlineCsvCache.h"
#include "research/SharedRegimeGridPortfolioBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace research {

// Continuous, fixed-rule three-calendar-year replay. Unlike the walk-forward
// tournament, this does not reserve six months as an OOS training segment.
// Indicators still use whatever causal history is available before each
// decision; entries are prohibited before the exact three-year start.
class FullPeriodShortBreakoutBacktestRunner {
    static bool loadFunding(const std::string& path, std::vector<FundingEvent>& out) {
        std::ifstream in(path);
        std::string line;
        if (!in || !std::getline(in, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != "timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms")
            return false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> f;
            std::size_t begin = 0;
            for (;;) {
                const auto comma = line.find(',', begin);
                f.push_back(line.substr(begin, comma == std::string::npos ? comma : comma - begin));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
            if (f.size() != 5) return false;
            try {
                const auto ts = std::stoll(f[0]);
                const auto source = std::stoll(f[1]);
                const auto mark = std::stod(f[2]);
                const auto rate = std::stod(f[3]);
                const auto lag = std::stoll(f[4]);
                const auto minuteOpen = ts - ts % 60000;
                if (ts <= 0 || source != minuteOpen || ts - source != lag ||
                    lag < 0 || lag > 120000 || !std::isfinite(mark) ||
                    mark <= 0 || !std::isfinite(rate)) return false;
                out.push_back({minuteOpen, mark, rate});
            } catch (...) { return false; }
        }
        return !out.empty() && std::is_sorted(
            out.begin(), out.end(),
            [](const FundingEvent& a, const FundingEvent& b) {
                return a.timestampMs < b.timestampMs;
            });
    }

public:
    static int run(const std::string& directory, const std::string& reportDirectory) {
        const auto path = [&](const char* name) {
            return (std::filesystem::path(directory) / name).string();
        };
        std::error_code ec;
        std::filesystem::create_directories(reportDirectory, ec);
        if (ec) return 2;

        market::KlineSeries m1, m15, h1, h4;
        std::string error;
        const std::vector<std::pair<const char*, market::KlineSeries*>> inputs = {
            {"BTCUSDT_1m.csv", &m1}, {"BTCUSDT_15m.csv", &m15},
            {"BTCUSDT_1h.csv", &h1}, {"BTCUSDT_4h.csv", &h4}
        };
        for (const auto& item : inputs) {
            if (!exchange::KlineCsvCache::load(path(item.first), *item.second, &error)) {
                std::cerr << "[FAIL] " << item.first << ": " << error << "\n";
                return 3;
            }
        }
        if (m1.interval != "1m" || m15.interval != "15m" ||
            h1.interval != "1h" || h4.interval != "4h" ||
            m1.symbol != "BTCUSDT" || m15.symbol != m1.symbol ||
            h1.symbol != m1.symbol || h4.symbol != m1.symbol ||
            m1.candles.empty() || m15.candles.empty() ||
            h1.candles.empty() || h4.candles.empty()) return 3;

        std::vector<FundingEvent> funding;
        if (!loadFunding(path("funding_events.csv"), funding)) {
            std::cerr << "[FAIL] funding history malformed or unavailable\n";
            return 4;
        }

        // Three calendar years ending at the last closed 1m candle. This
        // dataset crosses the 2024 leap day, so the exact span is 1096 days.
        constexpr std::int64_t threeYearsMs =
            1096LL * 24LL * 60LL * 60LL * 1000LL;
        const auto endMs = m1.candles.back().closeTimeMs;
        const auto startMs = endMs - threeYearsMs;
        if (m1.candles.front().openTimeMs > startMs ||
            m15.candles.front().openTimeMs > startMs ||
            h1.candles.front().openTimeMs > startMs ||
            h4.candles.front().openTimeMs > startMs ||
            m15.candles.back().closeTimeMs < endMs ||
            h1.candles.back().closeTimeMs < endMs ||
            h4.candles.back().closeTimeMs < endMs) {
            std::cerr << "[FAIL] local cache does not cover the exact three-year window\n";
            return 5;
        }
        for (std::size_t i = 1; i < m1.candles.size(); ++i) {
            if (m1.candles[i].openTimeMs - m1.candles[i - 1].openTimeMs != 60000) {
                std::cerr << "[FAIL] 1m cache gap or duplicate\n";
                return 5;
            }
        }

        SharedRegimeGridPortfolioBacktestConfig config;
        config.execution.initialEquity = 10000.0;
        config.execution.maxRiskFraction = 0.01;
        config.execution.maxGrossLeverage = 1.0;
        config.execution.takerFeeRate = 0.0005;
        config.execution.slippageBps = 2.0;
        config.strategy.useDecisionMatrix = true;
        config.strategy.shortOnly = true;
        config.strategy.disableUptrendPullback = true;
        config.strategy.disableRangeMeanReversion = true;
        config.strategy.forceTrendEntryModeOverride = true;
        config.strategy.trend.entryMode = TrendEntryMode::BreakoutOnly;
        config.strategy.tradeStartTimeMs = startMs;
        config.disableGridOrders = true;

        const auto result = SharedRegimeGridPortfolioBacktest{}.run(
            m1, m15, h1, h4, funding, config);
        if (!result.valid) {
            std::cerr << "[FAIL] full-period short-breakout backtest: "
                      << result.error << "\n";
            return 6;
        }

        const auto& x = result.portfolio.execution;
        std::size_t wins = 0, losses = 0, lossStreak = 0, maxLossStreak = 0;
        double winning = 0.0, losing = 0.0;
        for (const auto& trade : x.trades) {
            if (trade.side != SharedPortfolioSide::Short ||
                trade.sleeve != SharedPortfolioSleeve::Trend ||
                m1.candles[trade.entryBar].openTimeMs < startMs) {
                std::cerr << "[FAIL] non-short, non-trend, or pre-window trade detected\n";
                return 7;
            }
            if (trade.netPnl > 0.0) {
                ++wins; winning += trade.netPnl; lossStreak = 0;
            } else if (trade.netPnl < 0.0) {
                ++losses; losing += -trade.netPnl;
                maxLossStreak = std::max(maxLossStreak, ++lossStreak);
            }
        }

        const auto summaryPath =
            (std::filesystem::path(reportDirectory) /
             "full_3y_short_breakout_summary.txt").string();
        std::ofstream summary(summaryPath);
        if (!summary) return 8;
        summary << std::setprecision(12)
            << "experiment: BTCUSDT_full_3_calendar_year_short_breakout\n"
            << "data_source: committed_local_binance_usdm_archives_only\n"
            << "window_start_ms: " << startMs << "\n"
            << "window_end_ms: " << endMs << "\n"
            << "window_days: 1096\n"
            << "decision_timeframes: 4h,1h,15m\nexecution_timeframe: 1m\n"
            << "entry_mode: breakout_only\ndirection: short_only\n"
            << "regime_gate: decision_matrix_downtrend_only\n"
            << "long_entries: 0\nrange_entries: 0\ngrid_orders: 0\n"
            << "initial_equity_usdt: " << x.initialEquity << "\n"
            << "final_equity_usdt: " << x.finalEquity << "\n"
            << "net_pnl_usdt: " << x.netPnl << "\n"
            << "net_return_pct: " << (x.initialEquity > 0.0 ? x.netPnl / x.initialEquity * 100.0 : 0.0) << "\n"
            << "max_drawdown_pct: " << x.maxDrawdown * 100.0 << "\n"
            << "gross_pnl_usdt: " << x.grossPnl << "\n"
            << "fees_usdt: " << x.totalFees << "\n"
            << "slippage_usdt: " << x.totalSlippage << "\n"
            << "funding_usdt: " << x.totalFunding << "\n"
            << "trades: " << x.trades.size() << "\nwins: " << wins
            << "\nlosses: " << losses << "\nwin_rate_pct: "
            << (x.trades.empty() ? 0.0 : 100.0 * static_cast<double>(wins) / x.trades.size())
            << "\nprofit_factor: " << (losing > 0.0 ? winning / losing : (winning > 0.0 ? 999999.0 : 0.0))
            << "\nmax_consecutive_losses: " << maxLossStreak
            << "\naccepted_entries: " << x.acceptedEntries
            << "\nrejected_entries: " << x.rejectedEntries
            << "\nreal_orders_enabled: no\n"
            << "note: continuous full-period replay; no six-month OOS truncation; "
               "initial classifier warm-up remains causal and may produce Unknown regimes.\n";
        summary.close();

        const auto ledgerPath =
            (std::filesystem::path(reportDirectory) /
             "full_3y_short_breakout_trades.csv").string();
        std::ofstream ledger(ledgerPath);
        if (!ledger) return 8;
        ledger << "position_id,entry_time_ms,exit_time_ms,side,entry_price,exit_price,quantity,gross_pnl_usdt,fees_usdt,funding_usdt,slippage_usdt,net_pnl_usdt,mae_r,mfe_r,exit_reason\n"
               << std::setprecision(12);
        for (const auto& trade : x.trades) {
            if (trade.entryBar >= m1.candles.size() || trade.exitBar >= m1.candles.size())
                return 9;
            ledger << trade.positionId << ','
                   << m1.candles[trade.entryBar].openTimeMs << ','
                   << m1.candles[trade.exitBar].closeTimeMs << ",short,"
                   << trade.entryPrice << ',' << trade.exitPrice << ','
                   << trade.quantity << ',' << trade.grossPnl << ','
                   << trade.fees << ',' << trade.funding << ','
                   << trade.totalSlippage << ',' << trade.netPnl << ','
                   << trade.maeR << ',' << trade.mfeR << ','
                   << trade.exitReason << '\n';
        }
        std::cout << "[PASS] full three-calendar-year short-breakout replay\n"
                  << "window_start_ms: " << startMs << "\nwindow_end_ms: " << endMs
                  << "\nnet_return_pct: "
                  << (x.initialEquity > 0.0 ? x.netPnl / x.initialEquity * 100.0 : 0.0)
                  << "\ntrades: " << x.trades.size()
                  << "\nmax_drawdown_pct: " << x.maxDrawdown * 100.0 << "\n";
        return 0;
    }
};

} // namespace research
