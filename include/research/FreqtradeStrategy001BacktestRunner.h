#pragma once

#include "exchange/KlineCsvCache.h"
#include "research/FreqtradeStrategy001.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace research {

class FreqtradeStrategy001BacktestRunner {
    struct Funding { std::int64_t time = 0; double mark = 0.0; double rate = 0.0; };
    struct Trade {
        std::size_t entry = 0, exit = 0;
        double entryPrice = 0.0, exitPrice = 0.0, qty = 0.0;
        double gross = 0.0, fees = 0.0, funding = 0.0, slippage = 0.0, net = 0.0;
        double mae = 0.0, mfe = 0.0;
        std::string reason;
    };
    struct Position {
        bool open = false;
        std::size_t entry = 0;
        double entryPrice = 0.0, stop = 0.0, qty = 0.0, entryFee = 0.0;
        double funding = 0.0, entrySlippage = 0.0, mae = 0.0, mfe = 0.0;
        bool trailingArmed = false;
        double trailingPeak = 0.0;
    };
    struct Period {
        std::size_t trades = 0, wins = 0;
        double net = 0.0, gross = 0.0, fees = 0.0, funding = 0.0;
        double winGross = 0.0, lossGross = 0.0;
    };

    static bool loadFunding(const std::string& path, std::vector<Funding>& out) {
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
                const auto minute = ts - ts % 60000;
                if (ts <= 0 || source != minute || ts - source != lag ||
                    lag < 0 || lag > 120000 || !std::isfinite(mark) ||
                    mark <= 0.0 || !std::isfinite(rate)) return false;
                out.push_back({minute, mark, rate});
            } catch (...) { return false; }
        }
        return !out.empty() && std::is_sorted(out.begin(), out.end(),
            [](const Funding& a, const Funding& b) { return a.time < b.time; });
    }

    static std::string monthKey(std::int64_t ms) {
        const std::time_t seconds = static_cast<std::time_t>(ms / 1000);
        std::tm tm{};
#if defined(_WIN32)
        gmtime_s(&tm, &seconds);
#else
        gmtime_r(&seconds, &tm);
#endif
        char buffer[8]{};
        std::strftime(buffer, sizeof(buffer), "%Y-%m", &tm);
        return buffer;
    }

    static std::string yearKey(std::int64_t ms) {
        const auto month = monthKey(ms);
        return month.substr(0, 4);
    }

public:
    static int run(const std::string& directory, const std::string& reportDirectory,
                   double trailingStopPct = 0.0) {
        if (!std::isfinite(trailingStopPct) || trailingStopPct < 0.0 ||
            trailingStopPct >= 0.10) {
            std::cerr << "[FAIL] trailing stop percentage must be in [0, 0.10)\n";
            return 2;
        }
        const auto path = [&](const char* name) {
            return (std::filesystem::path(directory) / name).string();
        };
        std::error_code ec;
        std::filesystem::create_directories(reportDirectory, ec);
        if (ec) return 2;

        market::KlineSeries m1;
        std::string error;
        if (!exchange::KlineCsvCache::load(path("BTCUSDT_1m.csv"), m1, &error) ||
            m1.symbol != "BTCUSDT" || m1.interval != "1m" || m1.candles.empty()) {
            std::cerr << "[FAIL] cannot load local 1m cache: " << error << "\n";
            return 3;
        }
        for (std::size_t i = 1; i < m1.candles.size(); ++i) {
            if (m1.candles[i].openTimeMs - m1.candles[i - 1].openTimeMs != 60000) {
                std::cerr << "[FAIL] 1m cache gap or duplicate\n";
                return 4;
            }
        }
        std::vector<Funding> funding;
        if (!loadFunding(path("funding_events.csv"), funding)) {
            std::cerr << "[FAIL] funding history malformed or unavailable\n";
            return 5;
        }

        constexpr std::int64_t windowMs = 1096LL * 24LL * 60LL * 60LL * 1000LL;
        const auto endMs = m1.candles.back().closeTimeMs;
        const auto startMs = endMs - windowMs;
        if (m1.candles.front().openTimeMs > startMs) {
            std::cerr << "[FAIL] local 1m cache lacks three-year warm-up window\n";
            return 6;
        }

        // Aggregate complete UTC-aligned 5m candles from the committed 1m cache.
        market::KlineSeries m5;
        m5.symbol = "BTCUSDT"; m5.interval = "5m";
        for (std::size_t i = 0; i < m1.candles.size();) {
            const auto bucket = m1.candles[i].openTimeMs / 300000;
            const auto bucketStart = bucket * 300000;
            std::size_t j = i;
            while (j < m1.candles.size() &&
                   m1.candles[j].openTimeMs / 300000 == bucket) ++j;
            if (j - i == 5 && m1.candles[i].openTimeMs == bucketStart &&
                m1.candles[j - 1].openTimeMs == bucketStart + 240000) {
                market::Candle c;
                c.openTimeMs = bucketStart;
                c.closeTimeMs = bucketStart + 299999;
                c.open = m1.candles[i].open;
                c.high = m1.candles[i].high;
                c.low = m1.candles[i].low;
                c.close = m1.candles[j - 1].close;
                for (std::size_t k = i; k < j; ++k) {
                    c.high = std::max(c.high, m1.candles[k].high);
                    c.low = std::min(c.low, m1.candles[k].low);
                    c.volume += m1.candles[k].volume;
                }
                m5.candles.push_back(c);
            }
            i = j;
        }
        if (!m5.isValid() || m5.candles.size() < 100) {
            std::cerr << "[FAIL] failed to aggregate complete 5m candles\n";
            return 7;
        }
        const auto signals = FreqtradeStrategy001{}.generate(m5);
        std::vector<int> action(m1.candles.size(), 0);
        for (std::size_t i = 0; i < signals.size(); ++i) {
            if (!signals[i].valid || m5.candles[i].closeTimeMs < startMs) continue;
            const auto nextOpen = m5.candles[i].closeTimeMs + 1;
            const auto it = std::lower_bound(m1.candles.begin(), m1.candles.end(), nextOpen,
                [](const market::Candle& c, std::int64_t t) { return c.openTimeMs < t; });
            if (it == m1.candles.end()) continue;
            const auto index = static_cast<std::size_t>(it - m1.candles.begin());
            if (signals[i].enterLong) action[index] |= 1;
            if (signals[i].exitLong) action[index] |= 2;
        }

        constexpr double initialEquity = 10000.0;
        constexpr double riskFraction = 0.01;
        constexpr double leverageCap = 1.0;
        constexpr double feeRate = 0.0005;
        constexpr double slipRate = 0.0002;
        constexpr double stopFraction = 0.10;
        double cash = initialEquity, peak = initialEquity, maxDd = 0.0;
        double totalFees = 0.0, totalSlippage = 0.0, totalFunding = 0.0;
        double grossTotal = 0.0, netTotal = 0.0;
        std::size_t wins = 0, losses = 0, ambiguous = 0, entries = 0;
        Position pos;
        std::vector<Trade> trades;
        std::size_t fundingCursor = 0;
        std::vector<double> equityCurve;
        equityCurve.reserve(m1.candles.size());

        const auto closePosition = [&](std::size_t barIndex, double rawExit,
                                       const std::string& reason,
                                       Position& p, double& balance) {
            Trade t;
            t.entry = p.entry; t.exit = barIndex; t.qty = p.qty;
            t.entryPrice = p.entryPrice;
            t.exitPrice = rawExit * (1.0 - slipRate);
            t.gross = p.qty * (t.exitPrice - p.entryPrice);
            const double exitFee = p.qty * t.exitPrice * feeRate;
            t.fees = p.entryFee + exitFee;
            t.funding = p.funding;
            t.slippage = p.entrySlippage + p.qty * std::abs(t.exitPrice - rawExit);
            t.net = t.gross - t.fees + t.funding;
            t.mae = p.mae * p.qty; t.mfe = p.mfe * p.qty; t.reason = reason;
            balance += p.qty * (t.exitPrice - p.entryPrice) - exitFee;
            trades.push_back(t);
            return t;
        };

        for (std::size_t i = 0; i < m1.candles.size(); ++i) {
            const auto& bar = m1.candles[i];
            if (bar.openTimeMs < startMs) continue;

            while (fundingCursor < funding.size() && funding[fundingCursor].time <= bar.openTimeMs) {
                const auto& f = funding[fundingCursor++];
                if (pos.open && f.time >= m1.candles[pos.entry].openTimeMs) {
                    const double payment = -pos.qty * f.mark * f.rate;
                    pos.funding += payment; cash += payment; totalFunding += payment;
                }
            }

            bool closedThisBar = false;
            if (pos.open) {
                pos.mae = std::max(pos.mae, std::max(0.0, pos.entryPrice - bar.low));
                pos.mfe = std::max(pos.mfe, std::max(0.0, bar.high - pos.entryPrice));
                const double stop = pos.stop;
                const auto ageMinutes = static_cast<std::int64_t>(
                    (bar.openTimeMs - m1.candles[pos.entry].openTimeMs) / 60000);
                const double roi = ageMinutes >= 60 ? 0.01 :
                                   ageMinutes >= 30 ? 0.03 :
                                   ageMinutes >= 20 ? 0.04 : 0.05;
                const double roiPrice = pos.entryPrice * (1.0 + feeRate + roi) /
                    ((1.0 - slipRate) * (1.0 - feeRate));

                // Once the ROI threshold is reached, trailing variants arm a
                // protective stop. The new trail is evaluated from the next
                // 1m bar onward, avoiding optimistic same-bar high/low ordering.
                const double trailStop = pos.trailingArmed
                    ? pos.trailingPeak * (1.0 - trailingStopPct) : 0.0;
                const double effectiveStop = pos.trailingArmed
                    ? std::max(stop, trailStop) : stop;
                const bool stopHit = bar.open <= effectiveStop || bar.low <= effectiveStop;
                const bool roiHit = !pos.trailingArmed &&
                    (bar.open >= roiPrice || bar.high >= roiPrice);

                if (stopHit) {
                    if (roiHit) ++ambiguous;
                    const double raw = bar.open <= effectiveStop ? bar.open : effectiveStop;
                    const std::string reason = pos.trailingArmed && trailStop >= stop
                        ? "trailing_stop" : "stop_loss";
                    const auto trade = closePosition(i, raw, reason, pos, cash);
                    grossTotal += trade.gross; netTotal += trade.net;
                    totalFees += trade.fees; totalSlippage += trade.slippage;
                    if (trade.net > 0.0) ++wins; else ++losses;
                    pos.open = false; closedThisBar = true;
                } else if (roiHit && trailingStopPct > 0.0) {
                    pos.trailingArmed = true;
                    pos.trailingPeak = bar.high;
                } else if (roiHit) {
                    const double raw = bar.open >= roiPrice ? bar.open : roiPrice;
                    const auto trade = closePosition(i, raw, "roi_tier", pos, cash);
                    grossTotal += trade.gross; netTotal += trade.net;
                    totalFees += trade.fees; totalSlippage += trade.slippage;
                    if (trade.net > 0.0) ++wins; else ++losses;
                    pos.open = false; closedThisBar = true;
                } else if (pos.trailingArmed) {
                    // Update only after testing the stop derived from the prior
                    // bar's peak: no same-candle look-ahead.
                    pos.trailingPeak = std::max(pos.trailingPeak, bar.high);
                    if ((action[i] & 2) &&
                        bar.open * (1.0 - slipRate) * (1.0 - feeRate) >
                        pos.entryPrice * (1.0 + feeRate)) {
                        const auto trade = closePosition(i, bar.open,
                            "exit_signal_profit_only", pos, cash);
                        grossTotal += trade.gross; netTotal += trade.net;
                        totalFees += trade.fees; totalSlippage += trade.slippage;
                        if (trade.net > 0.0) ++wins; else ++losses;
                        pos.open = false; closedThisBar = true;
                    }
                } else if ((action[i] & 2) &&
                           bar.open * (1.0 - slipRate) * (1.0 - feeRate) >
                           pos.entryPrice * (1.0 + feeRate)) {
                    const auto trade = closePosition(i, bar.open, "exit_signal_profit_only", pos, cash);
                    grossTotal += trade.gross; netTotal += trade.net;
                    totalFees += trade.fees; totalSlippage += trade.slippage;
                    if (trade.net > 0.0) ++wins; else ++losses;
                    pos.open = false; closedThisBar = true;
                }
            }

            if (!pos.open && !closedThisBar && (action[i] & 1)) {
                const double rawEntry = bar.open;
                const double fill = rawEntry * (1.0 + slipRate);
                const double stop = fill * (1.0 - stopFraction);
                const double riskPerUnit = fill - stop + (fill + stop) * feeRate;
                const double riskQty = cash * riskFraction / riskPerUnit;
                const double notionalQty = cash * leverageCap / fill;
                const double qty = std::min(riskQty, notionalQty);
                if (std::isfinite(qty) && qty > 0.0) {
                    pos = Position{};
                    pos.open = true; pos.entry = i; pos.entryPrice = fill;
                    pos.stop = stop; pos.qty = qty;
                    pos.entryFee = qty * fill * feeRate;
                    pos.entrySlippage = qty * std::abs(fill - rawEntry);
                    cash -= pos.entryFee;
                    ++entries;
                    // The entry-minute OHLC is after the market-open fill. Apply
                    // stop/ROI checks immediately; if both barriers are touched,
                    // conservatively assume the stop happened first.
                    const double entryRoi = pos.entryPrice * (1.0 + feeRate + 0.05) /
                        ((1.0 - slipRate) * (1.0 - feeRate));
                    const bool entryStopHit = bar.low <= pos.stop;
                    const bool entryRoiHit = bar.high >= entryRoi;
                    if (entryStopHit) {
                        if (entryRoiHit) ++ambiguous;
                        const auto trade = closePosition(i, pos.stop,
                            entryRoiHit ? "entry_bar_both_stop_first" : "entry_bar_stop",
                            pos, cash);
                        grossTotal += trade.gross; netTotal += trade.net;
                        totalFees += trade.fees; totalSlippage += trade.slippage;
                        if (trade.net > 0.0) ++wins; else ++losses;
                        pos.open = false; closedThisBar = true;
                    } else if (entryRoiHit && trailingStopPct > 0.0) {
                        pos.trailingArmed = true;
                        pos.trailingPeak = bar.high;
                    } else if (entryRoiHit) {
                        const auto trade = closePosition(i, entryRoi, "entry_bar_roi", pos, cash);
                        grossTotal += trade.gross; netTotal += trade.net;
                        totalFees += trade.fees; totalSlippage += trade.slippage;
                        if (trade.net > 0.0) ++wins; else ++losses;
                        pos.open = false; closedThisBar = true;
                    }
                }
            }

            double marked = cash;
            if (pos.open) marked += pos.qty * (bar.close - pos.entryPrice);
            equityCurve.push_back(marked);
            peak = std::max(peak, marked);
            if (peak > 0.0) maxDd = std::max(maxDd, (peak - marked) / peak);
        }
        if (pos.open) {
            const auto i = m1.candles.size() - 1;
            const auto trade = closePosition(i, m1.candles[i].close, "end_of_data", pos, cash);
            grossTotal += trade.gross; netTotal += trade.net;
            totalFees += trade.fees; totalSlippage += trade.slippage;
            if (trade.net > 0.0) ++wins; else ++losses;
            pos.open = false;
            peak = std::max(peak, cash);
            if (peak > 0.0) maxDd = std::max(maxDd, (peak - cash) / peak);
        }
        const double finalEquity = cash;
        double grossWins = 0.0, grossLosses = 0.0;
        std::map<std::string, Period> monthly, yearly;
        for (const auto& t : trades) {
            const auto ms = m1.candles[t.exit].closeTimeMs;
            auto& m = monthly[monthKey(ms)];
            auto& y = yearly[yearKey(ms)];
            for (auto* p : {&m, &y}) {
                ++p->trades; p->net += t.net; p->gross += t.gross;
                p->fees += t.fees; p->funding += t.funding;
                if (t.net > 0.0) ++p->wins;
            }
            if (t.net > 0.0) grossWins += t.net;
            else grossLosses += -t.net;
        }

        const auto summaryPath = (std::filesystem::path(reportDirectory) /
            "strategy001_perpetual_summary.txt").string();
        std::ofstream summary(summaryPath);
        if (!summary) return 8;
        summary << std::setprecision(12)
            << "experiment: freqtrade_strategy001_perpetual_adaptation\n"
            << "source: https://github.com/freqtrade/freqtrade-strategies/blob/main/user_data/strategies/Strategy001.py\n"
            << "window_start_ms: " << startMs << "\nwindow_end_ms: " << endMs
            << "\nwindow_days: 1096\n"
            << "signal_timeframe: 5m\nexecution_timeframe: 1m\n"
            << "entry_fill: next_1m_open_market_with_2bps_slippage\n"
            << "exit_fill: next_1m_open_or_barrier_with_2bps_slippage\n"
            << "initial_equity_usdt: " << initialEquity << "\nfinal_equity_usdt: " << finalEquity
            << "\nnet_pnl_usdt: " << finalEquity - initialEquity
            << "\nnet_return_pct: " << (finalEquity / initialEquity - 1.0) * 100.0
            << "\nmax_drawdown_pct: " << maxDd * 100.0
            << "\ngross_pnl_usdt: " << grossTotal
            << "\nfees_usdt: " << totalFees
            << "\nslippage_usdt: " << totalSlippage
            << "\nfunding_usdt: " << totalFunding
            << "\ntrades: " << trades.size() << "\nentries: " << entries
            << "\nwins: " << wins << "\nlosses: " << losses
            << "\nwin_rate_pct: " << (trades.empty() ? 0.0 : 100.0 * wins / trades.size())
            << "\nprofit_factor: " << (grossLosses > 0.0 ? grossWins / grossLosses : 0.0)
            << "\nambiguous_stop_roi_bars: " << ambiguous
            << "\nmax_leverage: 1\nrisk_budget_fraction: 0.01\n"
            << "\nsource_exit_cross: EMA50 crosses ABOVE EMA100 (preserved as written)\n"
            << "roi_table: 0m=5%,20m=4%,30m=3%,60m=1%\nstoploss: -10%\n"
            << "exit_profit_only: true\n"
            << "trailing_stop: " << (trailingStopPct > 0.0 ? "true" : "false") << "\n"
            << "trailing_stop_pct: " << trailingStopPct << "\n"
            << "trailing_trigger: original ROI tier\n"
            << "trailing_same_bar_policy: arm on trigger bar, evaluate from next 1m bar\n"
            << "real_orders_enabled: no\n";
        summary.close();

        const auto ledgerPath = (std::filesystem::path(reportDirectory) /
            "strategy001_perpetual_trades.csv").string();
        std::ofstream ledger(ledgerPath);
        if (!ledger) return 9;
        ledger << "entry_time_ms,exit_time_ms,entry_price,exit_price,quantity,gross_pnl_usdt,fees_usdt,funding_usdt,slippage_usdt,net_pnl_usdt,mae_usdt,mfe_usdt,exit_reason\n"
               << std::setprecision(12);
        for (const auto& t : trades)
            ledger << m1.candles[t.entry].openTimeMs << ',' << m1.candles[t.exit].closeTimeMs
                   << ',' << t.entryPrice << ',' << t.exitPrice << ',' << t.qty
                   << ',' << t.gross << ',' << t.fees << ',' << t.funding << ','
                   << t.slippage << ',' << t.net << ',' << t.mae << ',' << t.mfe
                   << ',' << t.reason << '\n';

        const auto periodPath = (std::filesystem::path(reportDirectory) /
            "strategy001_perpetual_monthly.csv").string();
        std::ofstream periods(periodPath);
        if (!periods) return 10;
        periods << "period,trades,wins,net_pnl_usdt,gross_pnl_usdt,fees_usdt,funding_usdt\n"
                << std::setprecision(12);
        for (const auto& kv : yearly)
            periods << kv.first << ',' << kv.second.trades << ',' << kv.second.wins
                    << ',' << kv.second.net << ',' << kv.second.gross << ','
                    << kv.second.fees << ',' << kv.second.funding << '\n';
        for (const auto& kv : monthly)
            periods << kv.first << ',' << kv.second.trades << ',' << kv.second.wins
                    << ',' << kv.second.net << ',' << kv.second.gross << ','
                    << kv.second.fees << ',' << kv.second.funding << '\n';

        std::cout << "[PASS] Strategy001 perpetual adaptation replay\n"
                  << "net_return_pct: " << (finalEquity / initialEquity - 1.0) * 100.0
                  << "\ntrades: " << trades.size()
                  << "\nmax_drawdown_pct: " << maxDd * 100.0 << "\n";
        return 0;
    }
};

} // namespace research
