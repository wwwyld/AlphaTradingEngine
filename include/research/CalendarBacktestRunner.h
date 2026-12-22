#pragma once

#include "exchange/KlineCsvCache.h"
#include "research/SharedCalendarRegimePortfolioBacktest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace research {

class CalendarBacktestRunner {
    static bool parseFunding(const std::string& path,
        std::vector<SharedPortfolioFundingPoint>& funding, std::string& error) {
        std::ifstream input(path);
        std::string line;
        if (!input || !std::getline(input, line)) {
            error = "local_funding_csv_missing_or_invalid";
            return false;
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != "timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms") {
            error = "local_funding_csv_header_mismatch";
            return false;
        }
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> fields;
            std::size_t begin = 0;
            for (;;) {
                const auto comma = line.find(',', begin);
                fields.push_back(line.substr(begin, comma == std::string::npos
                    ? std::string::npos : comma - begin));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
            if (fields.size() != 5) {
                error = "malformed_funding_row";
                return false;
            }
            try {
                const auto timestamp = std::stoll(fields[0]);
                const auto sourceTimestamp = std::stoll(fields[1]);
                const auto mark = std::stod(fields[2]);
                const auto rate = std::stod(fields[3]);
                const auto lag = std::stoll(fields[4]);
                const auto minuteOpen = timestamp - timestamp % 60000;
                if (timestamp <= 0 || sourceTimestamp != minuteOpen ||
                    timestamp < sourceTimestamp || timestamp - sourceTimestamp != lag ||
                    lag < 0 || lag > 120000 || timestamp - minuteOpen >= 60000 ||
                    !std::isfinite(mark) || mark <= 0.0 || !std::isfinite(rate)) {
                    error = "invalid_funding_event_alignment_or_value";
                    return false;
                }
                funding.push_back({minuteOpen, mark, rate});
            } catch (...) {
                error = "invalid_numeric_funding_field";
                return false;
            }
        }
        if (funding.empty() || !std::is_sorted(funding.begin(), funding.end(),
            [](const auto& a, const auto& b) { return a.timestampMs < b.timestampMs; })) {
            error = "funding_events_empty_or_unordered";
            return false;
        }
        return true;
    }

    static const char* sleeveName(SharedPortfolioSleeve value) {
        return value == SharedPortfolioSleeve::Trend ? "trend" : "dynamic_grid";
    }
    static const char* sideName(SharedPortfolioSide value) {
        return value == SharedPortfolioSide::Long ? "long" : "short";
    }

    static bool writeTrades(const std::string& path,
        const SharedPortfolioExecutionResult& result,
        const market::KlineSeries& minuteBars) {
        std::ofstream out(path);
        if (!out) return false;
        out << "position_id,source_order_id,sleeve,side,entry_time_ms,exit_time_ms,entry_price,exit_price,quantity,gross_pnl_usdt,fees_usdt,funding_usdt,slippage_usdt,net_pnl_usdt,mae_price,mfe_price,mae_r,mfe_r,initial_stop_price,exit_reason\n";
        out << std::setprecision(12);
        std::vector<const SharedPortfolioExecutionTrade*> trades;
        for (const auto& trade : result.trades) trades.push_back(&trade);
        std::sort(trades.begin(), trades.end(), [](const auto* a, const auto* b) {
            if (a->exitBar != b->exitBar) return a->exitBar < b->exitBar;
            return a->positionId < b->positionId;
        });
        for (const auto* t : trades) {
            if (t->entryBar >= minuteBars.candles.size() ||
                t->exitBar >= minuteBars.candles.size()) return false;
            out << t->positionId << ',' << t->sourceOrderId << ','
                << sleeveName(t->sleeve) << ',' << sideName(t->side) << ','
                << minuteBars.candles[t->entryBar].openTimeMs << ','
                << minuteBars.candles[t->exitBar].closeTimeMs << ','
                << t->entryPrice << ',' << t->exitPrice << ',' << t->quantity << ','
                << t->grossPnl << ',' << t->fees << ',' << t->funding << ','
                << t->totalSlippage << ',' << t->netPnl << ','
                << t->maePrice << ',' << t->mfePrice << ','
                << t->maeR << ',' << t->mfeR << ','
                << t->initialStopPrice << ',' << t->exitReason << '\n';
        }
        return static_cast<bool>(out);
    }

public:
    static int run(const std::string& directory, const std::string& reportDirectory) {
        const auto dataPath = [&](const char* name) {
            return (std::filesystem::path(directory) / name).string();
        };
        const auto reportPath = [&](const char* name) {
            return (std::filesystem::path(reportDirectory) / name).string();
        };
        std::error_code ec;
        std::filesystem::create_directories(reportDirectory, ec);
        if (ec) {
            std::cerr << "[FAIL] cannot create calendar report directory: " << ec.message() << "\n";
            return 2;
        }

        market::KlineSeries minute, monthly, weekly, daily;
        std::string error;
        const struct { const char* file; market::KlineSeries* series; } inputs[] = {
            {"BTCUSDT_1m.csv", &minute}, {"BTCUSDT_1M.csv", &monthly},
            {"BTCUSDT_1w.csv", &weekly}, {"BTCUSDT_1d.csv", &daily}
        };
        for (const auto& item : inputs) {
            if (!exchange::KlineCsvCache::load(dataPath(item.file), *item.series, &error)) {
                std::cerr << "[FAIL] cannot load " << item.file << ": " << error << "\n";
                return 3;
            }
        }
        if (minute.symbol != "BTCUSDT" || minute.interval != "1m" ||
            monthly.interval != "1M" || weekly.interval != "1w" ||
            daily.interval != "1d" || minute.symbol != monthly.symbol ||
            minute.symbol != weekly.symbol || minute.symbol != daily.symbol) {
            std::cerr << "[FAIL] calendar backtest input symbol/interval mismatch\n";
            return 3;
        }

        std::vector<SharedPortfolioFundingPoint> funding;
        if (!parseFunding(dataPath("funding_events.csv"), funding, error)) {
            std::cerr << "[FAIL] funding input: " << error << "\n";
            return 4;
        }

        SharedCalendarRegimePortfolioConfig config;
        config.execution.initialEquity = 500.0;
        config.execution.maxRiskFraction = 0.01;
        config.execution.maxGrossLeverage = 1.0;
        config.execution.takerFeeRate = 0.0005;
        config.execution.slippageBps = 2.0;
        config.estimatedGridFundingCostRate = 0.001;

        // Independent, explicit starting parameters. These are not fitted on
        // the test interval; this first pass is a baseline diagnostic run.
        config.classifier.monthly = {2, 4, 8, 3, 4};
        config.classifier.weekly = {3, 6, 12, 5, 8};
        config.classifier.daily = {5, 10, 20, 10, 20};
        config.trend.fastEmaPeriod = 5;
        config.trend.pullbackEmaPeriod = 10;
        config.trend.atrPeriod = 14;
        config.trend.swingLookback = 10;
        config.trend.atrStopMultiplier = 1.5;
        config.trend.rewardRisk = 2.5;
        config.bounds.lookbackBars = 48;
        config.bounds.atrPeriod = 14;
        config.bounds.minimumHeightAtr = 2.0;
        config.grid.intervals = 8;
        config.grid.minimumHeightAtr = 2.0;
        config.grid.minimumNetRewardRisk = 2.5;
        config.grid.quantityPerLevel = 0.001;

        const auto result = SharedCalendarRegimePortfolioBacktest{}.run(
            minute, monthly, weekly, daily, funding, config);
        if (!result.valid) {
            std::cerr << "[FAIL] calendar shared portfolio backtest: " << result.error << "\n";
            return 5;
        }
        if (!writeTrades(reportPath("calendar_shared_portfolio_trades.csv"),
                         result.portfolio, minute)) {
            std::cerr << "[FAIL] cannot write calendar trade ledger\n";
            return 6;
        }

        // Persist raw directional structure as well as EMA features so score
        // saturation can be attributed to slope, spread, or structure terms.
        // Persist every causal daily decision so regime classification can be
        // audited independently of the small number of executed trades.
        {
            std::ofstream decisions(reportPath("calendar_daily_decisions.csv"));
            if (!decisions) {
                std::cerr << "[FAIL] cannot write calendar decision diagnostics\n";
                return 6;
            }
            decisions << "daily_close_time_ms,daily_open,daily_high,daily_low,daily_close,monthly_index,weekly_index,daily_index,"
                         "monthly_regime,weekly_regime,daily_regime,combined_regime,"
                         "monthly_up,monthly_down,monthly_range,weekly_up,weekly_down,weekly_range,"
                         "daily_up,daily_down,daily_range,combined_up,combined_down,combined_range,"
                         "monthly_ema_long_slope,monthly_ema_spread,monthly_structure_direction,monthly_range_efficiency,monthly_adx_proxy,monthly_atr_percent,monthly_ema_long_slope_atr,monthly_ema_spread_atr,monthly_range_width_atr,monthly_directional_flip_ratio,monthly_atr_swing_reversals,"
                         "weekly_ema_long_slope,weekly_ema_spread,weekly_structure_direction,weekly_range_efficiency,weekly_adx_proxy,weekly_atr_percent,weekly_ema_long_slope_atr,weekly_ema_spread_atr,weekly_range_width_atr,weekly_directional_flip_ratio,weekly_atr_swing_reversals,"
                         "daily_ema_long_slope,daily_ema_spread,daily_structure_direction,daily_range_efficiency,daily_adx_proxy,daily_atr_percent,daily_ema_long_slope_atr,daily_ema_spread_atr,daily_range_width_atr,daily_directional_flip_ratio,daily_atr_swing_reversals\n";
            decisions << std::setprecision(12);
            for (const auto& d : result.decisions) {
                const auto indexText = [](std::size_t index) {
                    return index == std::numeric_limits<std::size_t>::max()
                        ? std::string("NA") : std::to_string(index);
                };
                const auto regimeText = [](const market::RegimeScores& scores, bool valid) {
                    return valid ? std::string(market::toString(scores.strongest()))
                                 : std::string("unknown");
                };
                const auto featureValue = [](double value, bool valid) {
                    return valid ? value : 0.0;
                };
                const auto& candle = daily.candles[d.dailyIndex];
                decisions << candle.closeTimeMs << ','
                    << candle.open << ',' << candle.high << ','
                    << candle.low << ',' << candle.close << ','
                    << indexText(d.monthlyIndex) << ',' << indexText(d.weeklyIndex) << ','
                    << d.dailyIndex << ','
                    << regimeText(d.monthlyScores, d.valid) << ','
                    << regimeText(d.weeklyScores, d.valid) << ','
                    << regimeText(d.dailyScores, d.valid) << ','
                    << regimeText(d.combinedScores, d.valid) << ','
                    << d.monthlyScores.values[0] << ',' << d.monthlyScores.values[1] << ','
                    << d.monthlyScores.values[2] << ','
                    << d.weeklyScores.values[0] << ',' << d.weeklyScores.values[1] << ','
                    << d.weeklyScores.values[2] << ','
                    << d.dailyScores.values[0] << ',' << d.dailyScores.values[1] << ','
                    << d.dailyScores.values[2] << ','
                    << d.combinedScores.values[0] << ',' << d.combinedScores.values[1] << ','
                    << d.combinedScores.values[2] << ','
                    << featureValue(d.monthlyFeatures.emaLongSlope, d.valid) << ','
                    << featureValue(d.monthlyFeatures.emaSpread, d.valid) << ','
                    << featureValue(d.monthlyFeatures.structureDirection, d.valid) << ','
                    << featureValue(d.monthlyFeatures.rangeEfficiency, d.valid) << ','
                    << featureValue(d.monthlyFeatures.adxProxy, d.valid) << ','
                    << featureValue(d.monthlyFeatures.atrPercent, d.valid) << ','
                    << featureValue(d.monthlyFeatures.emaLongSlopeAtr, d.valid) << ','
                    << featureValue(d.monthlyFeatures.emaSpreadAtr, d.valid) << ','
                    << featureValue(d.monthlyFeatures.rangeWidthAtr, d.valid) << ','
                    << featureValue(d.monthlyFeatures.directionalFlipRatio, d.valid) << ','
                    << featureValue(d.monthlyFeatures.atrSwingReversals, d.valid) << ','
                    << featureValue(d.weeklyFeatures.emaLongSlope, d.valid) << ','
                    << featureValue(d.weeklyFeatures.emaSpread, d.valid) << ','
                    << featureValue(d.weeklyFeatures.structureDirection, d.valid) << ','
                    << featureValue(d.weeklyFeatures.rangeEfficiency, d.valid) << ','
                    << featureValue(d.weeklyFeatures.adxProxy, d.valid) << ','
                    << featureValue(d.weeklyFeatures.atrPercent, d.valid) << ','
                    << featureValue(d.weeklyFeatures.emaLongSlopeAtr, d.valid) << ','
                    << featureValue(d.weeklyFeatures.emaSpreadAtr, d.valid) << ','
                    << featureValue(d.weeklyFeatures.rangeWidthAtr, d.valid) << ','
                    << featureValue(d.weeklyFeatures.directionalFlipRatio, d.valid) << ','
                    << featureValue(d.weeklyFeatures.atrSwingReversals, d.valid) << ','
                    << featureValue(d.dailyFeatures.emaLongSlope, d.valid) << ','
                    << featureValue(d.dailyFeatures.emaSpread, d.valid) << ','
                    << featureValue(d.dailyFeatures.structureDirection, d.valid) << ','
                    << featureValue(d.dailyFeatures.rangeEfficiency, d.valid) << ','
                    << featureValue(d.dailyFeatures.adxProxy, d.valid) << ','
                    << featureValue(d.dailyFeatures.atrPercent, d.valid) << ','
                    << featureValue(d.dailyFeatures.emaLongSlopeAtr, d.valid) << ','
                    << featureValue(d.dailyFeatures.emaSpreadAtr, d.valid) << ','
                    << featureValue(d.dailyFeatures.rangeWidthAtr, d.valid) << ','
                    << featureValue(d.dailyFeatures.directionalFlipRatio, d.valid) << ','
                    << featureValue(d.dailyFeatures.atrSwingReversals, d.valid) << '\n';
            }
            if (!decisions) {
                std::cerr << "[FAIL] calendar decision diagnostics write failed\n";
                return 6;
            }
        }

        std::size_t validDecisions = 0, up = 0, down = 0, range = 0, unknown = 0;
        std::size_t monthlyUp = 0, monthlyDown = 0, monthlyRange = 0;
        std::size_t weeklyUp = 0, weeklyDown = 0, weeklyRange = 0;
        std::size_t dailyUp = 0, dailyDown = 0, dailyRange = 0;
        std::array<double, 3> monthlyScoreSum{}, weeklyScoreSum{}, dailyScoreSum{},
                              combinedScoreSum{};
        const auto recordScores = [](const market::RegimeScores& scores,
                                     std::size_t& upCount, std::size_t& downCount,
                                     std::size_t& rangeCount,
                                     std::array<double, 3>& sums) {
            const auto strongest = scores.strongest();
            if (strongest == market::Regime::Uptrend) ++upCount;
            else if (strongest == market::Regime::Downtrend) ++downCount;
            else if (strongest == market::Regime::Range) ++rangeCount;
            for (std::size_t k = 0; k < sums.size(); ++k) sums[k] += scores.values[k];
        };
        for (const auto& decision : result.decisions) {
            if (!decision.valid) { ++unknown; continue; }
            ++validDecisions;
            const auto regime = decision.combinedScores.strongest();
            if (regime == market::Regime::Uptrend) ++up;
            else if (regime == market::Regime::Downtrend) ++down;
            else if (regime == market::Regime::Range) ++range;
            else ++unknown;
            recordScores(decision.monthlyScores, monthlyUp, monthlyDown,
                         monthlyRange, monthlyScoreSum);
            recordScores(decision.weeklyScores, weeklyUp, weeklyDown,
                         weeklyRange, weeklyScoreSum);
            recordScores(decision.dailyScores, dailyUp, dailyDown,
                         dailyRange, dailyScoreSum);
            for (std::size_t k = 0; k < combinedScoreSum.size(); ++k)
                combinedScoreSum[k] += decision.combinedScores.values[k];
        }
        const auto meanScore = [&](const std::array<double, 3>& sums,
                                   std::size_t count, std::size_t index) {
            return count ? sums[index] / static_cast<double>(count) : 0.0;
        };
        double grossProfit = 0.0, grossLoss = 0.0;
        std::size_t wins = 0, losses = 0, maxConsecutiveLosses = 0, streak = 0;
        std::vector<const SharedPortfolioExecutionTrade*> ordered;
        for (const auto& trade : result.portfolio.trades) ordered.push_back(&trade);
        std::sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) {
            if (a->exitBar != b->exitBar) return a->exitBar < b->exitBar;
            return a->positionId < b->positionId;
        });
        for (const auto* trade : ordered) {
            if (trade->netPnl > 0.0) {
                grossProfit += trade->netPnl; ++wins; streak = 0;
            } else if (trade->netPnl < 0.0) {
                grossLoss += -trade->netPnl; ++losses; ++streak;
                maxConsecutiveLosses = std::max(maxConsecutiveLosses, streak);
            }
        }
        const double pf = grossLoss > 0.0 ? grossProfit / grossLoss :
            (grossProfit > 0.0 ? std::numeric_limits<double>::infinity() : 0.0);
        const auto& p = result.portfolio;
        std::ofstream summary(reportPath("calendar_shared_portfolio_summary.txt"));
        if (!summary) return 6;
        summary << std::setprecision(12)
            << "experiment: MWD_shared_portfolio_baseline_v1\n"
            << "decision_timeframes: 1M,1w,1d\nexecution_timeframe: 1m\n"
            << "initial_equity_usdt: " << p.initialEquity << "\n"
            << "final_equity_usdt: " << p.finalEquity << "\n"
            << "net_pnl_usdt: " << p.netPnl << "\n"
            << "net_return_pct: " << (p.initialEquity > 0.0 ? p.netPnl / p.initialEquity * 100.0 : 0.0) << "\n"
            << "max_drawdown_pct: " << p.maxDrawdown * 100.0 << "\n"
            << "gross_pnl_usdt: " << p.grossPnl << "\n"
            << "fees_usdt: " << p.totalFees << "\n"
            << "slippage_usdt: " << p.totalSlippage << "\n"
            << "funding_usdt: " << p.totalFunding << "\n"
            << "trades: " << p.trades.size() << "\n"
            << "wins: " << wins << "\nlosses: " << losses << "\n"
            << "win_rate_pct: " << (p.trades.empty() ? 0.0 : 100.0 * wins / p.trades.size()) << "\n"
            << "profit_factor: " << pf << "\n"
            << "max_consecutive_losses: " << maxConsecutiveLosses << "\n"
            << "valid_daily_decisions: " << validDecisions << "\n"
            << "unknown_or_warmup_daily_decisions: " << unknown << "\n"
            << "uptrend_days: " << up << "\ndowntrend_days: " << down
            << "\nrange_days: " << range << "\n"
            << "monthly_regime_up_days: " << monthlyUp
            << "\nmonthly_regime_down_days: " << monthlyDown
            << "\nmonthly_regime_range_days: " << monthlyRange
            << "\nweekly_regime_up_days: " << weeklyUp
            << "\nweekly_regime_down_days: " << weeklyDown
            << "\nweekly_regime_range_days: " << weeklyRange
            << "\ndaily_regime_up_days: " << dailyUp
            << "\ndaily_regime_down_days: " << dailyDown
            << "\ndaily_regime_range_days: " << dailyRange
            << "\nmonthly_score_mean_up: " << meanScore(monthlyScoreSum, validDecisions, 0)
            << "\nmonthly_score_mean_down: " << meanScore(monthlyScoreSum, validDecisions, 1)
            << "\nmonthly_score_mean_range: " << meanScore(monthlyScoreSum, validDecisions, 2)
            << "\nweekly_score_mean_up: " << meanScore(weeklyScoreSum, validDecisions, 0)
            << "\nweekly_score_mean_down: " << meanScore(weeklyScoreSum, validDecisions, 1)
            << "\nweekly_score_mean_range: " << meanScore(weeklyScoreSum, validDecisions, 2)
            << "\ndaily_score_mean_up: " << meanScore(dailyScoreSum, validDecisions, 0)
            << "\ndaily_score_mean_down: " << meanScore(dailyScoreSum, validDecisions, 1)
            << "\ndaily_score_mean_range: " << meanScore(dailyScoreSum, validDecisions, 2)
            << "\ncombined_score_mean_up: " << meanScore(combinedScoreSum, validDecisions, 0)
            << "\ncombined_score_mean_down: " << meanScore(combinedScoreSum, validDecisions, 1)
            << "\ncombined_score_mean_range: " << meanScore(combinedScoreSum, validDecisions, 2)
            << "\nmonthly_bars: " << monthly.candles.size()
            << "\nweekly_bars: " << weekly.candles.size()
            << "\ndaily_bars: " << daily.candles.size()
            << "\nminute_bars: " << minute.candles.size()
            << "\nfunding_events: " << funding.size()
            << "\neligible_grid_days: " << result.eligibleGridDays
            << "\nproposed_grid_levels: " << result.proposedGridLevels
            << "\naccepted_grid_levels: " << result.acceptedGridLevels
            << "\naccepted_entries: " << p.acceptedEntries
            << "\nrejected_entries: " << p.rejectedEntries
            << "\ncancelled_orders: " << p.cancelledOrders
            << "\nregime_unwinds: " << p.regimeUnwinds
            << "\nparameter_policy: fixed baseline; no OOS tuning"
            << "\nstatus: exploratory baseline only; not a walk-forward result\n";
        summary.close();
        if (!summary) return 6;

        std::cout << "=== BTCUSDT MONTHLY/WEEKLY/DAILY SHARED PORTFOLIO BACKTEST ===\n"
                  << "final_equity_usdt: " << p.finalEquity << "\n"
                  << "net_return_pct: " << (p.initialEquity > 0.0 ? p.netPnl / p.initialEquity * 100.0 : 0.0) << "\n"
                  << "max_drawdown_pct: " << p.maxDrawdown * 100.0 << "\n"
                  << "trades: " << p.trades.size() << "\n"
                  << "profit_factor: " << pf << "\n"
                  << "fees_usdt: " << p.totalFees << "\n"
                  << "slippage_usdt: " << p.totalSlippage << "\n"
                  << "funding_usdt: " << p.totalFunding << "\n"
                  << "trade_ledger: " << reportPath("calendar_shared_portfolio_trades.csv") << "\n";
        return 0;
    }
};

} // namespace research
