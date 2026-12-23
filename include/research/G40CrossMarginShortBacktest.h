#pragma once

#include "research/G40CrossMarginShortExecution.h"
#include "research/SharedPortfolioStrategyAdapter.h"
#include "research/SharedRegimeGridPortfolioBacktest.h"
#include "research/RegimeStrategyBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <vector>

namespace research {

struct G40SignalDiagnostic {
    std::int64_t signalCloseTimeMs = 0;
    double signalClose = 0.0;
    double stopPrice = 0.0;
    double targetPrice = 0.0;
    double riskMultiplier = 1.0;
    double strategyAtr = 0.0;
    double h1FastEma = 0.0;
    double h1SlowEma = 0.0;
    double h4FastEma = 0.0;
    double h4SlowEma = 0.0;
    double breakoutDistanceAtr = 0.0;
    double stopDistanceAtr = 0.0;
    double weeklyMomentum4 = 0.0;
    double weeklyMomentum12 = 0.0;
    bool weeklyGatePassed = true;
};

struct G40CrossMarginBacktestResult {
    bool valid = false;
    std::string error;
    std::size_t sourceG9ShortSignals = 0;
    std::size_t adapterShortOrders = 0;
    std::size_t unavailableMarkPriceMinutes = 0;
    std::size_t macroGateRejectedSignals = 0;
    std::size_t weeklyHistoryUnavailableSignals = 0;
    std::size_t weeklyPositiveMomentumRejectedSignals = 0;
    bool weekly12GateEnabled = false;
    bool weekly4And12GateEnabled = false;
    std::vector<G40SignalDiagnostic> shortSignalDiagnostics;
    G40CrossMarginResult execution;
};

// Uses the existing G9 breakout signal stream and the exact regime decisions
// supplied by the caller. It removes every long signal and supplies no grid
// schedule, then executes the remaining short orders with cross-margin sizing.
class G40CrossMarginShortBacktest {
public:
    G40CrossMarginBacktestResult runG9(
        const market::KlineSeries& tradeBars,
        const market::KlineSeries& markBars,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const market::KlineSeries& h4,
        const std::vector<FundingEvent>& fundingEvents,
        const G40CrossMarginConfig& config,
        const std::vector<std::int64_t>& unavailableMarkOpenTimes = {}) const {
        auto strategy = SharedRegimeGridPortfolioBacktestConfig{}.strategy;
        strategy.useDecisionMatrix = true;
        strategy.signalsOnly = true;
        strategy.tradeStartTimeMs = 0;
        strategy.forceTrendEntryModeOverride = true;
        strategy.trend.entryMode = TrendEntryMode::BreakoutOnly;
        strategy.sentimentSeries.clear();
        const auto generated = RegimeStrategyBacktest{}.run(
            m15, h1, h4, fundingEvents, strategy);
        G40CrossMarginBacktestResult failed;
        if (!generated.valid) {
            failed.error = generated.error;
            return failed;
        }
        std::vector<SharedPortfolioFundingPoint> funding;
        const auto executionStart = tradeBars.candles.empty()
            ? std::int64_t{0} : tradeBars.candles.front().openTimeMs;
        funding.reserve(fundingEvents.size());
        for (const auto& event : fundingEvents) {
            if (event.timestampMs >= executionStart)
                funding.push_back({event.timestampMs, event.markPrice, event.fundingRate});
        }
        auto result = run(tradeBars, markBars, m15, generated.regimes,
                          generated.trendSignals, funding, config,
                          unavailableMarkOpenTimes);
        return result;
    }

    G40CrossMarginBacktestResult run(
        const market::KlineSeries& tradeBars,
        const market::KlineSeries& markBars,
        const market::KlineSeries& m15,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& g9BreakoutSignals,
        const std::vector<SharedPortfolioFundingPoint>& funding,
        const G40CrossMarginConfig& config,
        const std::vector<std::int64_t>& unavailableMarkOpenTimes = {}) const {
        G40CrossMarginBacktestResult out;
        out.weekly12GateEnabled = config.requireWeekly12MomentumBearish;
        out.weekly4And12GateEnabled = config.requireWeekly4And12MomentumBearish;
        if (!tradeBars.isValid() || tradeBars.interval != "1m" ||
            !markBars.isValid() || markBars.interval != "1m" ||
            !m15.isValid() || m15.interval != "15m" ||
            tradeBars.symbol != m15.symbol || markBars.symbol != m15.symbol ||
            regimes15.size() != m15.candles.size() ||
            g9BreakoutSignals.size() != m15.candles.size()) {
            out.error = "invalid_g40_g9_signal_inputs";
            return out;
        }

        const auto weeklyCloses = buildCompleteWeeklyCloses(tradeBars);
        const auto weeklyMomentumAt = [&](std::int64_t timestampMs,
                                            std::size_t lookbackWeeks) {
            const auto it = std::upper_bound(
                weeklyCloses.begin(), weeklyCloses.end(), timestampMs,
                [](std::int64_t ts, const WeeklyClose& week) {
                    return ts < week.closeTimeMs;
                });
            if (it == weeklyCloses.begin()) return
                std::numeric_limits<double>::quiet_NaN();
            const auto index = static_cast<std::size_t>(
                std::distance(weeklyCloses.begin(), std::prev(it)));
            if (index < lookbackWeeks ||
                weeklyCloses[index - lookbackWeeks].close <= 0.0)
                return std::numeric_limits<double>::quiet_NaN();
            return weeklyCloses[index].close /
                weeklyCloses[index - lookbackWeeks].close - 1.0;
        };

        std::vector<BacktestSignal> longs(m15.candles.size());
        std::vector<BacktestSignal> shorts = g9BreakoutSignals;
        for (std::size_t i = 0; i < shorts.size(); ++i) {
            const auto& signal = shorts[i];
            const bool isPreWindowWarmupSignal =
                m15.candles[i].closeTimeMs < tradeBars.candles.front().openTimeMs;
            if (!signal.valid || signal.side != TradeSide::Short ||
                regimes15[i] != market::Regime::Downtrend ||
                isPreWindowWarmupSignal) {
                shorts[i] = BacktestSignal{};
                continue;
            }
            const double weeklyMomentum4 =
                weeklyMomentumAt(m15.candles[i].closeTimeMs, 4);
            const double weeklyMomentum12 =
                weeklyMomentumAt(m15.candles[i].closeTimeMs, 12);
            const bool weeklyGateRequired =
                config.requireWeekly12MomentumBearish ||
                config.requireWeekly4And12MomentumBearish;
            const bool weeklyHistoryAvailable =
                std::isfinite(weeklyMomentum12) &&
                (!config.requireWeekly4And12MomentumBearish ||
                 std::isfinite(weeklyMomentum4));
            bool weeklyGatePassed = true;
            if (config.requireWeekly4And12MomentumBearish) {
                weeklyGatePassed = weeklyHistoryAvailable &&
                    weeklyMomentum4 < 0.0 && weeklyMomentum12 < 0.0;
            } else if (config.requireWeekly12MomentumBearish) {
                weeklyGatePassed = weeklyHistoryAvailable && weeklyMomentum12 < 0.0;
            }
            ++out.sourceG9ShortSignals;
            out.shortSignalDiagnostics.push_back({
                m15.candles[i].closeTimeMs, signal.signalClose,
                signal.stopPrice, signal.targetPrice, signal.riskMultiplier,
                signal.strategyAtr, signal.h1FastEma, signal.h1SlowEma,
                signal.h4FastEma, signal.h4SlowEma,
                signal.breakoutDistanceAtr, signal.stopDistanceAtr,
                weeklyMomentum4, weeklyMomentum12, weeklyGatePassed
            });
            if (weeklyGateRequired && !weeklyGatePassed) {
                ++out.macroGateRejectedSignals;
                if (!weeklyHistoryAvailable)
                    ++out.weeklyHistoryUnavailableSignals;
                else
                    ++out.weeklyPositiveMomentumRejectedSignals;
                shorts[i] = BacktestSignal{};
                continue;
            }
        }

        const std::vector<RangeGridScheduledPlan> noGrid;
        SharedPortfolioStrategyAdapter adapter;
        const auto adapted = adapter.build(
            tradeBars, m15, regimes15, longs, shorts, noGrid,
            config.initialWalletBalance, 1.0);
        if (!adapted.valid) {
            out.error = adapted.error;
            return out;
        }
        out.adapterShortOrders = adapted.orders.size();
        if (adapted.gridOrders != 0) {
            out.error = "g40_grid_orders_must_be_disabled";
            return out;
        }

        out.unavailableMarkPriceMinutes = unavailableMarkOpenTimes.size();
        G40CrossMarginShortExecution execution;
        out.execution = execution.run(
            tradeBars, markBars, adapted.orders, adapted.regimes, funding, config,
            unavailableMarkOpenTimes);
        if (!out.execution.valid) {
            out.error = out.execution.error;
            return out;
        }
        out.valid = true;
        return out;
    }

private:
    struct WeeklyClose {
        std::int64_t closeTimeMs = 0;
        double close = 0.0;
    };

    static std::vector<WeeklyClose> buildCompleteWeeklyCloses(
        const market::KlineSeries& minuteBars) {
        constexpr std::int64_t dayMs = 86400000;
        constexpr std::int64_t weekMs = 7 * dayMs;
        struct BuildingWeek {
            std::int64_t startMs = 0;
            std::int64_t firstOpenMs = 0;
            std::int64_t lastCloseMs = 0;
            double close = 0.0;
        };
        std::vector<BuildingWeek> building;
        for (const auto& candle : minuteBars.candles) {
            const auto day = candle.openTimeMs / dayMs;
            const auto weekday = (day + 3) % 7; // 1970-01-01 was Thursday.
            const auto weekStartMs = (day - weekday) * dayMs;
            if (building.empty() || building.back().startMs != weekStartMs) {
                building.push_back({weekStartMs, candle.openTimeMs,
                                    candle.closeTimeMs, candle.close});
            } else {
                building.back().lastCloseMs = candle.closeTimeMs;
                building.back().close = candle.close;
            }
        }
        std::vector<WeeklyClose> out;
        out.reserve(building.size());
        for (const auto& week : building) {
            if (week.firstOpenMs != week.startMs ||
                week.lastCloseMs != week.startMs + weekMs - 1)
                continue;
            out.push_back({week.lastCloseMs, week.close});
        }
        return out;
    }
};

} // namespace research
