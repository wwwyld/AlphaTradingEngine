#pragma once

#include "research/RangeGridPlanSchedule.h"
#include "research/RangeGridSimulator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

// Stateful replay for H1-revised plans. Equity, funding and open inventory
// persist across plan revisions; filled positions retain their original geometry.
class DynamicRangeGridSimulator {
public:
    RangeGridSimulationResult run(
        const market::KlineSeries& minuteBars,
        const std::vector<RangeGridScheduledPlan>& schedule,
        const std::vector<RangeGridFundingEvent>& fundingEvents = {},
        RangeGridSimulationConfig config = {}) const {
        RangeGridSimulationResult out;
        out.initialEquity = config.initialEquity;
        out.finalEquity = config.initialEquity;
        const auto fail = [&](const char* message) {
            out.valid = false;
            out.error = message;
            return out;
        };
        const std::size_t n = minuteBars.candles.size();
        if (!minuteBars.isValid() || minuteBars.interval != "1m" || n == 0 ||
            schedule.empty() || schedule.front().executionBarIndex != 0 ||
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
            config.maxSameSideNotionalFraction > 1.0)
            return fail("invalid_dynamic_grid_simulation_input");

        std::size_t lastScheduleBar = 0;
        for (std::size_t i = 0; i < schedule.size(); ++i) {
            const auto& update = schedule[i];
            if (update.executionBarIndex >= n ||
                update.executionTimeMs != minuteBars.candles[update.executionBarIndex].openTimeMs ||
                (i && update.executionBarIndex <= lastScheduleBar) ||
                (update.rangeActive && update.plan.eligible &&
                 update.plan.levels.empty()))
                return fail("invalid_dynamic_grid_schedule");
            lastScheduleBar = update.executionBarIndex;
        }
        for (std::size_t i = 0; i < fundingEvents.size(); ++i) {
            const auto& e = fundingEvents[i];
            const auto it = std::lower_bound(minuteBars.candles.begin(),
                minuteBars.candles.end(), e.timestampMs,
                [](const market::Candle& c, std::int64_t t) { return c.openTimeMs < t; });
            if (it == minuteBars.candles.end() || it->openTimeMs != e.timestampMs ||
                !std::isfinite(e.markPrice) || e.markPrice <= 0.0 ||
                !std::isfinite(e.fundingRate) ||
                (i && e.timestampMs <= fundingEvents[i - 1].timestampMs))
                return fail("invalid_or_unaligned_funding_event");
        }

        struct Position {
            bool open = true;
            std::uint64_t orderId = 0;
            bool isLong = true;
            double quantity = 0.0, entry = 0.0, stop = 0.0, target = 0.0;
            double entryFee = 0.0, funding = 0.0;
            std::int64_t entryTimeMs = 0;
        };
        RangeGridPlanLifecycle lifecycle;
        std::vector<Position> positions;
        std::vector<std::uint64_t> orderIds;
        double equity = config.initialEquity;
        const double slip = config.slippageBps / 10000.0;
        std::size_t scheduleIndex = 0, fundingIndex = 0;
        bool rangeActive = false;

        auto emit = [&](RangeGridEventType type, std::size_t bar, std::int64_t time,
                        const RangeGridLevelCandidate& level, double price,
                        double fee, double funding, double pnl, const char* reason) {
            RangeGridLedgerEvent e;
            e.type = type; e.barIndex = bar; e.timestampMs = time;
            e.isLong = level.isLong; e.price = price; e.quantity = level.quantity;
            e.fee = fee; e.funding = funding; e.netPnl = pnl; e.reason = reason;
            const auto it = std::find_if(orderIds.begin(), orderIds.end(),
                [&](std::uint64_t id) { return id == 0; });
            (void)it;
            e.levelIndex = static_cast<std::size_t>(std::distance(
                orderIds.begin(), std::find(orderIds.begin(), orderIds.end(), 0)));
            out.ledger.push_back(e);
        };
        auto levelFor = [&](std::uint64_t id) -> RangeGridLevelCandidate {
            const auto it = std::find_if(lifecycle.orders().begin(), lifecycle.orders().end(),
                [&](const RangeGridLifecycleOrder& o) { return o.id == id; });
            return it == lifecycle.orders().end() ? RangeGridLevelCandidate{} : it->level;
        };
        auto logLifecycle = [&](const RangeGridPlanLifecycle::UpdateResult& update,
                                std::size_t bar) {
            for (const auto& event : update.events) {
                if (event.type == RangeGridLifecycleEventType::OrderPlaced) {
                    RangeGridLedgerEvent e; e.type = RangeGridEventType::OrderPlaced;
                    e.barIndex = bar; e.timestampMs = event.timestampMs;
                    e.isLong = event.level.isLong; e.price = event.level.entry;
                    e.quantity = event.level.quantity; e.reason = "dynamic_plan_order";
                    out.ledger.push_back(e);
                } else if (event.type == RangeGridLifecycleEventType::OrderCancelled) {
                    RangeGridLedgerEvent e; e.type = RangeGridEventType::OrderCancelled;
                    e.barIndex = bar; e.timestampMs = event.timestampMs;
                    e.isLong = event.level.isLong; e.price = event.level.entry;
                    e.quantity = event.level.quantity; e.reason = "dynamic_plan_replaced";
                    out.ledger.push_back(e); ++out.cancelledOrders;
                }
            }
        };
        auto openCount = [&]() {
            return static_cast<std::size_t>(std::count_if(positions.begin(), positions.end(),
                [](const Position& p) { return p.open; }));
        };
        auto sameSideCount = [&](bool side) {
            return static_cast<std::size_t>(std::count_if(positions.begin(), positions.end(),
                [&](const Position& p) { return p.open && p.isLong == side; }));
        };
        auto sameSideNotional = [&](bool side) {
            double v = 0.0; for (const auto& p : positions)
                if (p.open && p.isLong == side) v += p.quantity * p.entry;
            return v;
        };
        auto totalNotional = [&]() {
            double v = 0.0; for (const auto& p : positions)
                if (p.open) v += p.quantity * p.entry;
            return v;
        };
        auto totalRisk = [&]() {
            double v = 0.0; for (const auto& p : positions) if (p.open) {
                const double stop = p.stop * (p.isLong ? 1.0 - slip : 1.0 + slip);
                v += p.quantity * (std::abs(p.entry - stop) +
                    (p.entry + stop) * config.takerFeeRate);
            } return v;
        };
        auto close = [&](Position& p, std::size_t barIndex, double raw,
                         RangeGridEventType type, const char* reason) {
            const double px = raw * (p.isLong ? 1.0 - slip : 1.0 + slip);
            const double fee = p.quantity * px * config.takerFeeRate;
            const double gross = p.quantity * (p.isLong ? px - p.entry : p.entry - px);
            const double net = gross - p.entryFee - fee + p.funding;
            equity += gross - fee; out.totalFees += fee + p.entryFee;
            out.netPnl += net;
            if (type == RangeGridEventType::StopLoss) ++out.stopExits;
            if (type == RangeGridEventType::TakeProfit) ++out.targetExits;
            if (type == RangeGridEventType::RegimeUnwind) ++out.regimeUnwinds;
            const auto time = type == RangeGridEventType::EndOfDataUnwind
                ? minuteBars.candles[barIndex].closeTimeMs
                : minuteBars.candles[barIndex].openTimeMs;
            RangeGridLedgerEvent e; e.type = type; e.barIndex = barIndex;
            e.timestampMs = time; e.isLong = p.isLong; e.price = px;
            e.quantity = p.quantity; e.fee = fee; e.funding = p.funding;
            e.netPnl = net; e.reason = reason; out.ledger.push_back(e);
            p.open = false;
            if (!lifecycle.markPositionClosed(p.orderId, barIndex, time))
                out.error = "dynamic_grid_lifecycle_close_mismatch";
        };

        for (std::size_t i = 0; i < n; ++i) {
            const auto& bar = minuteBars.candles[i];
            // Apply plan revisions at the scheduled 1m open. Existing positions
            // retain their entry, stop and target; only resting orders reconcile.
            if (scheduleIndex < schedule.size() &&
                schedule[scheduleIndex].executionBarIndex == i) {
                const auto& revision = schedule[scheduleIndex++];
                auto update = lifecycle.update(revision.plan, revision.rangeActive,
                                               i, bar.openTimeMs);
                if (!update.accepted) return fail("dynamic_grid_plan_update_rejected");
                logLifecycle(update, i);
                if (!revision.rangeActive) {
                    rangeActive = false;
                    for (auto& p : positions) if (p.open)
                        close(p, i, bar.open, RangeGridEventType::RegimeUnwind,
                              "range_regime_inactive");
                    if (!out.error.empty()) return fail("dynamic_grid_lifecycle_close_mismatch");
                } else {
                    rangeActive = true;
                }
            }

            while (fundingIndex < fundingEvents.size() &&
                   fundingEvents[fundingIndex].timestampMs <= bar.openTimeMs) {
                const auto& f = fundingEvents[fundingIndex++];
                for (auto& p : positions) if (p.open && f.timestampMs >= p.entryTimeMs) {
                    const double signedQty = p.isLong ? p.quantity : -p.quantity;
                    const double payment = -signedQty * f.markPrice * f.fundingRate;
                    p.funding += payment; equity += payment; out.totalFunding += payment;
                    RangeGridLedgerEvent e; e.type = RangeGridEventType::FundingPayment;
                    e.barIndex = i; e.timestampMs = f.timestampMs; e.isLong = p.isLong;
                    e.price = f.markPrice; e.quantity = p.quantity; e.funding = payment;
                    e.reason = "funding_settled"; out.ledger.push_back(e);
                }
            }

            if (!rangeActive) continue;
            for (auto& p : positions) if (p.open) {
                const bool stopHit = p.isLong
                    ? (bar.open <= p.stop || bar.low <= p.stop)
                    : (bar.open >= p.stop || bar.high >= p.stop);
                const bool targetHit = p.isLong
                    ? (bar.open >= p.target || bar.high >= p.target)
                    : (bar.open <= p.target || bar.low <= p.target);
                if (stopHit) close(p, i, p.isLong
                    ? (bar.open <= p.stop ? bar.open : p.stop)
                    : (bar.open >= p.stop ? bar.open : p.stop),
                    RangeGridEventType::StopLoss,
                    targetHit ? "both_barriers_stop_first" : "stop_loss");
                else if (targetHit) close(p, i, p.isLong
                    ? (bar.open >= p.target ? bar.open : p.target)
                    : (bar.open <= p.target ? bar.open : p.target),
                    RangeGridEventType::TakeProfit, "take_profit");
            }
            if (!out.error.empty()) return fail("dynamic_grid_lifecycle_close_mismatch");

            for (const auto& order : lifecycle.orders()) {
                if (!order.pending || openCount() >= config.maxOpenLevels) continue;
                const auto& level = order.level;
                const bool touched = level.isLong
                    ? (bar.open <= level.entry || bar.low <= level.entry)
                    : (bar.open >= level.entry || bar.high >= level.entry);
                if (!touched) continue;
                const double raw = level.isLong
                    ? (bar.open <= level.entry ? bar.open : level.entry)
                    : (bar.open >= level.entry ? bar.open : level.entry);
                const double fill = raw * (level.isLong ? 1.0 + slip : 1.0 - slip);
                const bool geometry = level.isLong
                    ? fill > level.stop && fill < level.target
                    : fill < level.stop && fill > level.target;
                if (!geometry) { ++out.rejectedOrders; continue; }
                const double notional = level.quantity * fill;
                const double stopFill = level.stop * (level.isLong ? 1.0 - slip : 1.0 + slip);
                const double risk = level.quantity * (std::abs(fill - stopFill) +
                    (fill + stopFill) * config.takerFeeRate);
                if (sameSideCount(level.isLong) >= config.maxSameSideOpenLevels ||
                    sameSideNotional(level.isLong) + notional >
                        equity * config.maxSameSideNotionalFraction + 1e-9 ||
                    totalRisk() + risk > equity * config.maxAggregateRiskFraction + 1e-9 ||
                    totalNotional() + notional > equity * config.maxLeverage + 1e-9)
                    continue;
                Position p; p.orderId = order.id; p.isLong = level.isLong;
                p.quantity = level.quantity; p.entry = fill; p.stop = level.stop;
                p.target = level.target; p.entryFee = notional * config.takerFeeRate;
                p.entryTimeMs = bar.openTimeMs; equity -= p.entryFee;
                out.totalFees += p.entryFee;
                if (!lifecycle.markFilled(order.id, i, bar.openTimeMs))
                    return fail("dynamic_grid_lifecycle_fill_mismatch");
                positions.push_back(p); ++out.fills;
                RangeGridLedgerEvent e; e.type = RangeGridEventType::OrderFilled;
                e.barIndex = i; e.timestampMs = bar.openTimeMs; e.isLong = p.isLong;
                e.price = fill; e.quantity = p.quantity; e.fee = p.entryFee;
                e.reason = "dynamic_limit_touch_with_adverse_slippage";
                out.ledger.push_back(e);
                auto& filled = positions.back();
                if (filled.isLong ? bar.low <= filled.stop : bar.high >= filled.stop)
                    close(filled, i, filled.stop, RangeGridEventType::StopLoss,
                          "entry_and_stop_same_minute");
            }
            if (!out.error.empty()) return fail("dynamic_grid_lifecycle_close_mismatch");
        }

        // Settle remaining positions and cancel all outstanding orders at EOD.
        for (auto& p : positions) if (p.open)
            close(p, n - 1, minuteBars.candles.back().close,
                  RangeGridEventType::EndOfDataUnwind, "end_of_data");
        if (!out.error.empty()) return fail("dynamic_grid_lifecycle_close_mismatch");
        const auto final = lifecycle.update({}, false, n - 1,
            minuteBars.candles.back().closeTimeMs);
        if (!final.accepted) return fail("dynamic_grid_end_of_data_deactivation_failed");
        logLifecycle(final, n - 1);
        out.finalEquity = equity;
        out.netPnl = equity - config.initialEquity;
        out.valid = std::isfinite(equity) && std::isfinite(out.netPnl);
        if (!out.valid) out.error = "non_finite_dynamic_grid_result";
        return out;
    }
};

} // namespace research
