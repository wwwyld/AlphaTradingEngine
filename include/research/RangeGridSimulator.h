#pragma once

#include "research/DynamicRangeGrid.h"
#include "research/RangeGridPlanLifecycle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

struct RangeGridFundingEvent {
    std::int64_t timestampMs = 0;
    double markPrice = 0.0;
    double fundingRate = 0.0;
};

enum class RangeGridEventType {
    OrderPlaced, OrderFilled, OrderCancelled, OrderRejected, OrderBlocked, OrderRearmed,
    StopLoss, TakeProfit, RegimeUnwind, EndOfDataUnwind, FundingPayment
};

struct RangeGridLedgerEvent {
    RangeGridEventType type = RangeGridEventType::OrderPlaced;
    std::size_t levelIndex = 0;
    std::size_t barIndex = 0;
    std::int64_t timestampMs = 0;
    bool isLong = true;
    double price = 0.0;
    double quantity = 0.0;
    double fee = 0.0;
    double funding = 0.0;
    double netPnl = 0.0;
    std::string reason;
};

struct RangeGridSimulationConfig {
    double initialEquity = 10000.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
    double maxLeverage = 1.0;
    double maxAggregateRiskFraction = 0.01;
    std::size_t maxOpenLevels = 4;
    std::size_t maxSameSideOpenLevels = 2;
    double maxSameSideNotionalFraction = 0.5;
    bool rearmAfterTakeProfit = false;
    std::size_t rearmCooldownBars = 1;
};

struct RangeGridSimulationResult {
    bool valid = false;
    std::string error;
    double initialEquity = 0.0;
    double finalEquity = 0.0;
    double netPnl = 0.0;
    double totalFees = 0.0;
    double totalFunding = 0.0;
    std::size_t fills = 0;
    std::size_t cancelledOrders = 0;
    std::size_t rejectedOrders = 0;
    std::size_t stopExits = 0;
    std::size_t targetExits = 0;
    std::size_t regimeUnwinds = 0;
    std::vector<RangeGridLedgerEvent> ledger;
};

// Deterministic 1m OHLC simulator for one frozen grid plan. The plan must be
// generated from information available before bars[0]. It is never recalculated
// from future candles inside this replay.
class RangeGridSimulator {
public:
    RangeGridSimulationResult run(
        const market::KlineSeries& minuteBars,
        const RangeGridPlan& plan,
        const std::vector<bool>& rangeActive,
        const std::vector<RangeGridFundingEvent>& fundingEvents = {},
        RangeGridSimulationConfig config = {}) const {
        RangeGridSimulationResult out;
        out.initialEquity = config.initialEquity;
        out.finalEquity = config.initialEquity;
        const std::size_t n = minuteBars.candles.size();
        if (!minuteBars.isValid() || minuteBars.interval != "1m" || n == 0 ||
            rangeActive.size() != n || !plan.eligible || plan.levels.empty() ||
            !std::isfinite(config.initialEquity) || config.initialEquity <= 0.0 ||
            !std::isfinite(config.takerFeeRate) || config.takerFeeRate < 0.0 ||
            config.takerFeeRate > 0.1 || !std::isfinite(config.slippageBps) ||
            config.slippageBps < 0.0 || config.slippageBps >= 10000.0 ||
            !std::isfinite(config.maxLeverage) || config.maxLeverage <= 0.0 ||
            !std::isfinite(config.maxAggregateRiskFraction) ||
            config.maxAggregateRiskFraction <= 0.0 ||
            config.maxAggregateRiskFraction > 1.0 || config.maxOpenLevels == 0 ||
            config.maxSameSideOpenLevels == 0 ||
            !std::isfinite(config.maxSameSideNotionalFraction) ||
            config.maxSameSideNotionalFraction <= 0.0 ||
            config.maxSameSideNotionalFraction > 1.0) {
            out.error = "invalid_grid_simulation_input";
            return out;
        }
        for (std::size_t i = 0; i < fundingEvents.size(); ++i) {
            const auto& e = fundingEvents[i];
            const auto candleIt = std::lower_bound(
                minuteBars.candles.begin(), minuteBars.candles.end(), e.timestampMs,
                [](const market::Candle& candle, std::int64_t timestamp) {
                    return candle.openTimeMs < timestamp;
                });
            if (candleIt == minuteBars.candles.end() ||
                candleIt->openTimeMs != e.timestampMs ||
                !std::isfinite(e.markPrice) || e.markPrice <= 0.0 ||
                !std::isfinite(e.fundingRate) ||
                (i > 0 && e.timestampMs <= fundingEvents[i - 1].timestampMs)) {
                out.error = "invalid_or_unaligned_funding_event";
                return out;
            }
        }
        for (const auto& level : plan.levels) {
            if (!assessRangeGridLevel(level, RangeGridCostModel{}, 0.000001).valid) {
                out.error = "invalid_grid_level_geometry";
                return out;
            }
        }

        struct Position {
            bool open = false;
            std::size_t levelIndex = 0;
            std::uint64_t lifecycleOrderId = 0;
            bool isLong = true;
            double quantity = 0.0;
            double entry = 0.0;
            double stop = 0.0;
            double target = 0.0;
            double entryFee = 0.0;
            double funding = 0.0;
            std::int64_t entryTimeMs = 0;
        };
        std::vector<bool> pending(plan.levels.size(), true);
        std::vector<bool> inventoryBlockedLogged(plan.levels.size(), false);
        std::vector<std::size_t> lastExitBar(plan.levels.size(), n);
        bool rangeLifecycleTerminated = false;
        std::vector<Position> positions;
        positions.reserve(config.maxOpenLevels);
        const double slip = config.slippageBps / 10000.0;
        double equity = config.initialEquity;
        std::size_t fundingIndex = 0;

        auto addEvent = [&](RangeGridEventType type, std::size_t level,
                            std::size_t bar, std::int64_t time, bool isLong,
                            double price, double qty, double fee, double funding,
                            double pnl, const char* reason) {
            RangeGridLedgerEvent e;
            e.type = type; e.levelIndex = level; e.barIndex = bar;
            e.timestampMs = time; e.isLong = isLong; e.price = price;
            e.quantity = qty; e.fee = fee; e.funding = funding;
            e.netPnl = pnl; e.reason = reason;
            out.ledger.push_back(e);
        };
        RangeGridPlanLifecycle lifecycle;
        const auto initialLifecycle = lifecycle.update(
            plan, true, 0, minuteBars.candles.front().openTimeMs);
        if (!initialLifecycle.accepted ||
            lifecycle.pendingOrderCount() != plan.levels.size()) {
            out.error = "initial_grid_lifecycle_reconciliation_failed";
            return out;
        }
        std::vector<std::uint64_t> lifecycleOrderIds;
        lifecycleOrderIds.reserve(plan.levels.size());
        for (const auto& order : lifecycle.orders())
            lifecycleOrderIds.push_back(order.id);

        // Record the complete initial order book before replaying the first bar.
        for (std::size_t k = 0; k < plan.levels.size(); ++k) {
            const auto& level = plan.levels[k];
            addEvent(RangeGridEventType::OrderPlaced, k, 0,
                minuteBars.candles.front().openTimeMs, level.isLong,
                level.entry, level.quantity, 0.0, 0.0, 0.0,
                "initial_grid_order");
        }
        auto openCount = [&]() {
            return static_cast<std::size_t>(std::count_if(
                positions.begin(), positions.end(),
                [](const Position& p) { return p.open; }));
        };
        auto grossNotional = [&]() {
            double value = 0.0;
            for (const auto& p : positions)
                if (p.open) value += p.quantity * p.entry;
            return value;
        };
        auto sameSideOpenCount = [&](bool isLong) {
            return static_cast<std::size_t>(std::count_if(
                positions.begin(), positions.end(), [&](const Position& p) {
                    return p.open && p.isLong == isLong;
                }));
        };
        auto sameSideNotional = [&](bool isLong) {
            double value = 0.0;
            for (const auto& p : positions)
                if (p.open && p.isLong == isLong) value += p.quantity * p.entry;
            return value;
        };
        auto aggregateRisk = [&]() {
            double value = 0.0;
            for (const auto& p : positions) {
                if (!p.open) continue;
                const double stopFill = p.stop *
                    (p.isLong ? 1.0 - slip : 1.0 + slip);
                value += p.quantity * (std::abs(p.entry - stopFill) +
                    (p.entry + stopFill) * config.takerFeeRate);
            }
            return value;
        };
        auto closePosition = [&](Position& p, std::size_t barIndex,
                                 double rawPrice, RangeGridEventType type,
                                 const char* reason) {
            const double exit = rawPrice * (p.isLong ? 1.0 - slip : 1.0 + slip);
            const double exitFee = p.quantity * exit * config.takerFeeRate;
            const double gross = p.quantity * (p.isLong
                ? exit - p.entry : p.entry - exit);
            const double net = gross - p.entryFee - exitFee + p.funding;
            equity += gross - exitFee;
            out.totalFees += p.entryFee + exitFee;
            out.netPnl += net;
            if (type == RangeGridEventType::StopLoss) ++out.stopExits;
            if (type == RangeGridEventType::TakeProfit) ++out.targetExits;
            if (type == RangeGridEventType::RegimeUnwind) ++out.regimeUnwinds;
            const auto eventTime = type == RangeGridEventType::EndOfDataUnwind
                ? minuteBars.candles[barIndex].closeTimeMs
                : minuteBars.candles[barIndex].openTimeMs;
            addEvent(type, p.levelIndex, barIndex,
                eventTime, p.isLong,
                exit, p.quantity, exitFee, p.funding, net, reason);
            p.open = false;
            if (!lifecycle.markPositionClosed(p.lifecycleOrderId, barIndex,
                                               eventTime)) {
                out.valid = false;
                out.error = "grid_lifecycle_position_close_mismatch";
            }
            if (type == RangeGridEventType::TakeProfit &&
                config.rearmAfterTakeProfit && !rangeLifecycleTerminated) {
                RangeGridLifecycleEvent rearmEvent;
                if (!lifecycle.rearm(p.lifecycleOrderId, barIndex, eventTime,
                                     &rearmEvent)) {
                    out.valid = false;
                    out.error = "grid_lifecycle_rearm_mismatch";
                }
                pending[p.levelIndex] = true;
                lastExitBar[p.levelIndex] = barIndex;
                addEvent(RangeGridEventType::OrderRearmed, p.levelIndex,
                    barIndex, eventTime, p.isLong, p.entry, p.quantity,
                    0.0, 0.0, 0.0, "take_profit_rearm_scheduled");
            }
        };

        for (std::size_t i = 0; i < n; ++i) {
            const auto& bar = minuteBars.candles[i];
            while (fundingIndex < fundingEvents.size() &&
                   fundingEvents[fundingIndex].timestampMs <= bar.openTimeMs) {
                const auto& f = fundingEvents[fundingIndex++];
                for (auto& p : positions) {
                    if (!p.open || f.timestampMs < p.entryTimeMs) continue;
                    const double signedQty = p.isLong ? p.quantity : -p.quantity;
                    const double payment = -signedQty * f.markPrice * f.fundingRate;
                    p.funding += payment;
                    equity += payment;
                    out.totalFunding += payment;
                    addEvent(RangeGridEventType::FundingPayment, p.levelIndex, i,
                        f.timestampMs, p.isLong, f.markPrice, p.quantity,
                        0.0, payment, 0.0, "funding_settled");
                }
            }

            if (!rangeActive[i]) {
                const auto deactivated = lifecycle.update(
                    {}, false, i, bar.openTimeMs);
                if (!deactivated.accepted) {
                    out.error = "grid_lifecycle_deactivation_failed";
                    return out;
                }
                rangeLifecycleTerminated = true;
                for (std::size_t k = 0; k < pending.size(); ++k) {
                    if (!pending[k]) continue;
                    pending[k] = false;
                    ++out.cancelledOrders;
                    addEvent(RangeGridEventType::OrderCancelled, k, i,
                        bar.openTimeMs, plan.levels[k].isLong,
                        plan.levels[k].entry, plan.levels[k].quantity,
                        0.0, 0.0, 0.0, "range_regime_inactive");
                }
                for (auto& p : positions)
                    if (p.open) closePosition(p, i, bar.open,
                        RangeGridEventType::RegimeUnwind, "range_regime_inactive");
                continue;
            }
            // A range episode is one-way: once invalidated, this frozen plan
            // cannot be revived by a later true value in rangeActive.
            if (rangeLifecycleTerminated) continue;

            // Existing inventory is checked before any new order can fill.
            for (auto& p : positions) {
                if (!p.open) continue;
                const bool stopHit = p.isLong
                    ? (bar.open <= p.stop || bar.low <= p.stop)
                    : (bar.open >= p.stop || bar.high >= p.stop);
                const bool targetHit = p.isLong
                    ? (bar.open >= p.target || bar.high >= p.target)
                    : (bar.open <= p.target || bar.low <= p.target);
                if (stopHit) {
                    const double px = p.isLong
                        ? (bar.open <= p.stop ? bar.open : p.stop)
                        : (bar.open >= p.stop ? bar.open : p.stop);
                    closePosition(p, i, px, RangeGridEventType::StopLoss,
                                  targetHit ? "both_barriers_stop_first" : "stop_loss");
                } else if (targetHit) {
                    const double px = p.isLong
                        ? (bar.open >= p.target ? bar.open : p.target)
                        : (bar.open <= p.target ? bar.open : p.target);
                    closePosition(p, i, px, RangeGridEventType::TakeProfit, "take_profit");
                }
            }

            for (std::size_t k = 0; k < pending.size(); ++k) {
                if (!pending[k]) continue;
                if (lastExitBar[k] != n &&
                    (i <= lastExitBar[k] ||
                     i - lastExitBar[k] <= config.rearmCooldownBars)) continue;
                const auto& level = plan.levels[k];
                const bool touched = level.isLong
                    ? (bar.open <= level.entry || bar.low <= level.entry)
                    : (bar.open >= level.entry || bar.high >= level.entry);
                if (!touched) continue;
                if (openCount() >= config.maxOpenLevels) continue;
                const double rawFill = level.isLong
                    ? (bar.open <= level.entry ? bar.open : level.entry)
                    : (bar.open >= level.entry ? bar.open : level.entry);
                const double fill = rawFill * (level.isLong ? 1.0 + slip : 1.0 - slip);
                const double qty = level.quantity;
                const bool fillGeometryValid = level.isLong
                    ? (fill > level.stop && fill < level.target)
                    : (fill < level.stop && fill > level.target);
                if (!fillGeometryValid) {
                    pending[k] = false;
                    ++out.rejectedOrders;
                    addEvent(RangeGridEventType::OrderRejected, k, i,
                        bar.openTimeMs, level.isLong, fill, qty, 0.0,
                        0.0, 0.0, "slippage_invalidated_level_geometry");
                    continue;
                }
                const double notional = qty * fill;
                const double sameSideCap = equity * config.maxSameSideNotionalFraction;
                if (sameSideOpenCount(level.isLong) >= config.maxSameSideOpenLevels ||
                    sameSideNotional(level.isLong) + notional > sameSideCap + 1e-9) {
                    if (!inventoryBlockedLogged[k]) {
                        addEvent(RangeGridEventType::OrderBlocked, k, i,
                            bar.openTimeMs, level.isLong, fill, qty, 0.0,
                            0.0, 0.0, "same_side_inventory_cap_waiting");
                        inventoryBlockedLogged[k] = true;
                    }
                    continue;
                }
                const double stopFill = level.stop *
                    (level.isLong ? 1.0 - slip : 1.0 + slip);
                const double risk = qty * (std::abs(fill - stopFill) +
                    (fill + stopFill) * config.takerFeeRate);
                const double maxRisk = equity * config.maxAggregateRiskFraction;
                const double maxNotional = equity * config.maxLeverage;
                if (!std::isfinite(fill) || fill <= 0.0 ||
                    aggregateRisk() + risk > maxRisk + 1e-9 ||
                    grossNotional() + notional > maxNotional + 1e-9) {
                    pending[k] = false;
                    ++out.rejectedOrders;
                    addEvent(RangeGridEventType::OrderRejected, k, i,
                        bar.openTimeMs, level.isLong, fill, qty, 0.0,
                        0.0, 0.0, "aggregate_risk_or_leverage_limit");
                    continue;
                }
                Position p;
                p.open = true; p.levelIndex = k;
                p.lifecycleOrderId = lifecycleOrderIds[k];
                p.isLong = level.isLong;
                p.quantity = qty; p.entry = fill; p.stop = level.stop;
                p.target = level.target;
                p.entryFee = notional * config.takerFeeRate;
                p.entryTimeMs = bar.openTimeMs;
                equity -= p.entryFee;
                out.totalFees += p.entryFee;
                positions.push_back(p);
                if (!lifecycle.markFilled(lifecycleOrderIds[k], i,
                                          bar.openTimeMs)) {
                    out.error = "grid_lifecycle_fill_mismatch";
                    return out;
                }
                pending[k] = false;
                ++out.fills;
                addEvent(RangeGridEventType::OrderFilled, k, i,
                    bar.openTimeMs, level.isLong, fill, qty, p.entryFee,
                    0.0, 0.0, "limit_touch_with_adverse_slippage");

                // Intrabar path is unknowable after a limit fill. A stop touch
                // is honored immediately; a target touch is deferred to the
                // next minute, preventing optimistic same-minute profit exits.
                auto& filled = positions.back();
                const bool sameBarStop = filled.isLong
                    ? bar.low <= filled.stop : bar.high >= filled.stop;
                if (sameBarStop) {
                    closePosition(filled, i, filled.stop,
                        RangeGridEventType::StopLoss, "entry_and_stop_same_minute");
                }
            }
        }

        // No positions or resting orders are carried beyond the supplied data.
        const auto finalLifecycle = lifecycle.update(
            {}, false, n - 1, minuteBars.candles.back().closeTimeMs);
        if (!finalLifecycle.accepted) {
            out.error = "grid_lifecycle_end_of_data_deactivation_failed";
            return out;
        }
        for (std::size_t k = 0; k < pending.size(); ++k) {
            if (!pending[k]) continue;
            pending[k] = false;
            ++out.cancelledOrders;
            addEvent(RangeGridEventType::OrderCancelled, k, n - 1,
                minuteBars.candles.back().closeTimeMs, plan.levels[k].isLong,
                plan.levels[k].entry, plan.levels[k].quantity,
                0.0, 0.0, 0.0, "end_of_data");
        }
        for (auto& p : positions)
            if (p.open) closePosition(p, n - 1, minuteBars.candles.back().close,
                RangeGridEventType::EndOfDataUnwind, "end_of_data");
        out.finalEquity = equity;
        out.valid = out.error.empty() && std::isfinite(equity) &&
                    std::isfinite(out.netPnl) && std::isfinite(out.totalFees) &&
                    std::isfinite(out.totalFunding);
        if (!out.valid && out.error.empty())
            out.error = "non_finite_simulation_result";
        return out;
    }
};

} // namespace research
