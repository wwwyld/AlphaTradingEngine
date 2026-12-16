#pragma once

#include "market/MarketRegime.h"
#include "research/DynamicRangeGrid.h"
#include "research/PortfolioBacktestEngine.h"
#include "research/RangeGridPlanSchedule.h"
#include "research/SharedTrendGridPortfolioExecution.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace research {

struct SharedPortfolioStrategyAdapterResult {
    bool valid = false;
    std::string error;
    std::vector<SharedPortfolioEntryOrder> orders;
    std::vector<SharedPortfolioRegimePoint> regimes;
    std::size_t trendOrders = 0;
    std::size_t gridOrders = 0;
};

// Converts already-computed, closed-candle strategy decisions into the shared
// 1m engine's deterministic order stream. It does not calculate indicators:
// signal arrays and grid plans must have been produced causally upstream.
class SharedPortfolioStrategyAdapter {
public:
    SharedPortfolioStrategyAdapterResult build(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& uptrendSignals,
        const std::vector<BacktestSignal>& downtrendSignals,
        const std::vector<RangeGridScheduledPlan>& gridSchedule,
        double initialEquity = 10000.0,
        double maxRiskFraction = 0.01) const {
        SharedPortfolioStrategyAdapterResult out;
        const auto fail = [&](const char* message) {
            out.valid = false; out.error = message; return out;
        };
        if (!minuteBars.isValid() || !m15.isValid() ||
            minuteBars.interval != "1m" || m15.interval != "15m" ||
            minuteBars.symbol != m15.symbol ||
            regimes15.size() != m15.candles.size() ||
            uptrendSignals.size() != m15.candles.size() ||
            downtrendSignals.size() != m15.candles.size() ||
            !std::isfinite(initialEquity) || initialEquity <= 0.0 ||
            !std::isfinite(maxRiskFraction) || maxRiskFraction <= 0.0 ||
            maxRiskFraction > 1.0)
            return fail("invalid_shared_strategy_adapter_input");

        const auto nextMinuteOpen = [&](std::int64_t afterTime) {
            return std::lower_bound(minuteBars.candles.begin(),
                minuteBars.candles.end(), afterTime,
                [](const market::Candle& candle, std::int64_t time) {
                    return candle.openTimeMs < time;
                });
        };

        std::uint64_t nextOrderId = 1;
        // When replaying an OOS slice, seed the account with the latest regime
        // known before its first minute open. Older warm-up decisions must not
        // collapse onto bar zero and create conflicting regime events.
        const auto firstUnclosed = std::lower_bound(
            m15.candles.begin(), m15.candles.end(),
            minuteBars.candles.front().openTimeMs,
            [](const market::Candle& candle, std::int64_t time) {
                return candle.closeTimeMs < time;
            });
        const std::size_t firstUnclosedIndex = static_cast<std::size_t>(
            firstUnclosed - m15.candles.begin());
        const bool hasPriorClosed = firstUnclosedIndex > 0;
        const std::size_t latestPriorClosed = hasPriorClosed
            ? firstUnclosedIndex - 1 : 0;
        if (hasPriorClosed)
            out.regimes.push_back({0, regimes15[latestPriorClosed]});

        for (const auto& revision : gridSchedule) {
            if (revision.executionBarIndex >= minuteBars.candles.size() ||
                revision.executionTimeMs !=
                    minuteBars.candles[revision.executionBarIndex].openTimeMs)
                return fail("invalid_grid_schedule_for_shared_adapter");
            // The schedule is built from the causal M15/H1 execution timeline.
            // Preserve its initial Range state even when the first M15 close
            // occurs after minute bar zero.
            if (revision.rangeActive) {
                out.regimes.push_back({revision.executionBarIndex, market::Regime::Range});
            }
        }
        const std::size_t firstSignalIndex = hasPriorClosed
            ? latestPriorClosed : firstUnclosedIndex;
        for (std::size_t i = firstSignalIndex; i < m15.candles.size(); ++i) {
            const auto actionable = nextMinuteOpen(m15.candles[i].closeTimeMs + 1);
            if (actionable == minuteBars.candles.end()) continue;
            const auto executionBar = static_cast<std::size_t>(
                actionable - minuteBars.candles.begin());
            const auto regime = regimes15[i];
            if (regime != market::Regime::Unknown &&
                regime != market::Regime::Uptrend &&
                regime != market::Regime::Downtrend &&
                regime != market::Regime::Range)
                return fail("invalid_m15_regime_value");
            out.regimes.push_back({executionBar, regime});

            const BacktestSignal* signal = nullptr;
            SharedPortfolioSide side = SharedPortfolioSide::Long;
            if (regime == market::Regime::Uptrend) {
                signal = &uptrendSignals[i]; side = SharedPortfolioSide::Long;
            } else if (regime == market::Regime::Downtrend) {
                signal = &downtrendSignals[i]; side = SharedPortfolioSide::Short;
            }
            if (!signal || !signal->valid || signal->side == TradeSide::Flat)
                continue;
            if ((side == SharedPortfolioSide::Long && signal->side != TradeSide::Long) ||
                (side == SharedPortfolioSide::Short && signal->side != TradeSide::Short))
                continue;
            if (!std::isfinite(signal->stopPrice) || signal->stopPrice <= 0.0 ||
                !std::isfinite(signal->targetPrice) || signal->targetPrice < 0.0 ||
                !std::isfinite(signal->riskMultiplier) || signal->riskMultiplier <= 0.0)
                return fail("invalid_trend_signal_geometry");
            const double reference = std::isfinite(signal->signalClose) &&
                signal->signalClose > 0.0 ? signal->signalClose : actionable->open;
            const double stopDistance = std::abs(reference - signal->stopPrice);
            if (!std::isfinite(stopDistance) || stopDistance <= 0.0)
                return fail("invalid_trend_signal_stop_distance");
            const double requestedQty = initialEquity * maxRiskFraction *
                signal->riskMultiplier / stopDistance;
            SharedPortfolioEntryOrder order;
            order.orderId = nextOrderId++;
            order.activationBar = executionBar;
            order.sleeve = SharedPortfolioSleeve::Trend;
            order.side = side;
            order.kind = SharedPortfolioOrderKind::MarketAtOpen;
            order.requestedQuantity = requestedQty;
            order.stopPrice = signal->stopPrice;
            order.targetPrice = signal->targetPrice;
            order.signalFeatures = {
                signal->signalClose, signal->strategyAtr, signal->trendEma,
                signal->h1FastEma, signal->h1SlowEma,
                signal->h4FastEma, signal->h4SlowEma,
                signal->priorHigh, signal->priorLow,
                signal->swingLow, signal->swingHigh,
                signal->breakoutDistanceAtr, signal->stopDistanceAtr,
                signal->targetDistanceAtr,
                signal->pullbackDetected, signal->breakoutConfirmed
            };
            out.orders.push_back(order);
            ++out.trendOrders;
        }

        for (std::size_t i = 0; i < gridSchedule.size(); ++i) {
            const auto& revision = gridSchedule[i];
            if (revision.executionBarIndex >= minuteBars.candles.size() ||
                revision.executionTimeMs !=
                    minuteBars.candles[revision.executionBarIndex].openTimeMs ||
                (i && revision.executionBarIndex <=
                    gridSchedule[i - 1].executionBarIndex))
                return fail("invalid_grid_schedule_for_shared_adapter");
            if (!revision.rangeActive || !revision.plan.eligible) continue;
            const std::size_t expiry = i + 1 < gridSchedule.size()
                ? gridSchedule[i + 1].executionBarIndex
                : std::numeric_limits<std::size_t>::max();
            for (const auto& level : revision.plan.levels) {
                if (!std::isfinite(level.entry) || !std::isfinite(level.stop) ||
                    !std::isfinite(level.target) || !std::isfinite(level.quantity) ||
                    level.entry <= 0.0 || level.stop <= 0.0 ||
                    level.target <= 0.0 || level.quantity <= 0.0)
                    return fail("invalid_grid_level_for_shared_adapter");
                SharedPortfolioEntryOrder order;
                order.orderId = nextOrderId++;
                order.activationBar = revision.executionBarIndex;
                order.sleeve = SharedPortfolioSleeve::DynamicGrid;
                order.side = level.isLong ? SharedPortfolioSide::Long
                                          : SharedPortfolioSide::Short;
                order.kind = SharedPortfolioOrderKind::Limit;
                order.requestedQuantity = level.quantity;
                order.limitPrice = level.entry;
                order.stopPrice = level.stop;
                order.targetPrice = level.target;
                order.rangeOnly = true;
                order.expiryBar = expiry;
                out.orders.push_back(order);
                ++out.gridOrders;
            }
        }

        std::stable_sort(out.orders.begin(), out.orders.end(),
            [](const SharedPortfolioEntryOrder& a,
               const SharedPortfolioEntryOrder& b) {
                if (a.activationBar != b.activationBar)
                    return a.activationBar < b.activationBar;
                return a.orderId < b.orderId;
            });
        std::stable_sort(out.regimes.begin(), out.regimes.end(),
            [](const SharedPortfolioRegimePoint& a,
               const SharedPortfolioRegimePoint& b) {
                return a.executionBar < b.executionBar;
            });
        std::vector<SharedPortfolioRegimePoint> uniqueRegimes;
        uniqueRegimes.reserve(out.regimes.size());
        for (const auto& point : out.regimes) {
            if (!uniqueRegimes.empty() &&
                uniqueRegimes.back().executionBar == point.executionBar) {
                if (uniqueRegimes.back().regime != point.regime)
                    return fail("conflicting_regime_decisions_at_same_minute");
                continue;
            }
            uniqueRegimes.push_back(point);
        }
        out.regimes = std::move(uniqueRegimes);
        out.valid = true;
        return out;
    }
};

} // namespace research
