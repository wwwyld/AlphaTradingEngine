#pragma once

#include "market/Candle.h"
#include "market/MarketRegime.h"
#include "research/SharedPortfolioAccount.h"
#include "research/SharedPortfolioRiskBudget.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace research {

enum class SharedPortfolioOrderKind { MarketAtOpen, Limit };

// Immutable strategy values captured on the closed signal candle. These travel
// with the order so a later fill/exit can be attributed to its original setup.
struct SharedPortfolioSignalFeatures {
    double signalClose = 0.0;
    double strategyAtr = 0.0;
    double trendEma = 0.0;
    double h1FastEma = 0.0;
    double h1SlowEma = 0.0;
    double h4FastEma = 0.0;
    double h4SlowEma = 0.0;
    double priorHigh = 0.0;
    double priorLow = 0.0;
    double swingLow = 0.0;
    double swingHigh = 0.0;
    double breakoutDistanceAtr = 0.0;
    double stopDistanceAtr = 0.0;
    double targetDistanceAtr = 0.0;
    bool pullbackDetected = false;
    bool breakoutConfirmed = false;
};

struct SharedPortfolioEntryOrder {
    std::uint64_t orderId = 0;
    std::size_t activationBar = 0;
    SharedPortfolioSleeve sleeve = SharedPortfolioSleeve::Trend;
    SharedPortfolioSide side = SharedPortfolioSide::Long;
    SharedPortfolioOrderKind kind = SharedPortfolioOrderKind::MarketAtOpen;
    double requestedQuantity = 0.0;
    double limitPrice = 0.0;
    double stopPrice = 0.0;
    double targetPrice = 0.0;
    // Grid orders are automatically cancelled when the closed regime is not Range.
    bool rangeOnly = false;
    std::size_t expiryBar = std::numeric_limits<std::size_t>::max();
    SharedPortfolioSignalFeatures signalFeatures;
};

struct SharedPortfolioRegimePoint {
    std::size_t executionBar = 0;
    market::Regime regime = market::Regime::Unknown;
};

struct SharedPortfolioFundingPoint {
    std::int64_t timestampMs = 0;
    double markPrice = 0.0;
    double fundingRate = 0.0;
};

struct SharedPortfolioExecutionConfig {
    double initialEquity = 10000.0;
    double maxRiskFraction = 0.01;
    double maxGrossLeverage = 1.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
    bool unwindGridOnRangeExit = true;
    // Research ablation: 0 preserves each signal's target; positive values
    // rebuild trend target from the actual fill and initial stop distance.
    double trendTargetRiskReward = 0.0;
    // When enabled, trend positions ignore regime handoffs and exit only at
    // their initial stop or target barrier (or end of available data).
    bool holdTrendUntilBarrier = false;
    // Require this much favorable price excursion before a trend-regime
    // handoff may close the position. Zero preserves immediate handoff.
    double trendRegimeExitMinR = 0.0;
    // -1 inherits trendRegimeExitMinR; 0 keeps immediate handoff for shorts.
    double trendRegimeExitMinRShort = -1.0;
};

struct SharedPortfolioExecutionTrade {
    std::uint64_t positionId = 0;
    std::uint64_t sourceOrderId = 0;
    SharedPortfolioSleeve sleeve = SharedPortfolioSleeve::Trend;
    SharedPortfolioSide side = SharedPortfolioSide::Long;
    std::size_t entryBar = 0;
    std::size_t exitBar = 0;
    double quantity = 0.0;
    double entryPrice = 0.0;
    double exitPrice = 0.0;
    double grossPnl = 0.0;
    double entrySlippage = 0.0;
    double exitSlippage = 0.0;
    double totalSlippage = 0.0;
    double fees = 0.0;
    double funding = 0.0;
    double netPnl = 0.0;
    double initialStopPrice = 0.0;
    double initialRiskUsdt = 0.0;
    double maePrice = 0.0;
    double mfePrice = 0.0;
    double maeR = 0.0;
    double mfeR = 0.0;
    double stopGapLossUsdt = 0.0;
    SharedPortfolioSignalFeatures signalFeatures;
    std::string exitReason;
};

struct SharedPortfolioExecutionResult {
    bool valid = false;
    std::string error;
    double initialEquity = 0.0;
    double finalEquity = 0.0;
    double totalFees = 0.0;
    double totalSlippage = 0.0;
    double totalFunding = 0.0;
    double grossPnl = 0.0;
    double netPnl = 0.0;
    double maxDrawdown = 0.0;
    std::size_t acceptedEntries = 0;
    std::size_t rejectedEntries = 0;
    std::size_t cancelledOrders = 0;
    std::size_t regimeUnwinds = 0;
    std::vector<SharedPortfolioExecutionTrade> trades;
    std::vector<SharedPortfolioLedgerEvent> ledger;
};

class SharedTrendGridPortfolioExecution {
public:
    SharedPortfolioExecutionResult run(
        const market::KlineSeries& minuteBars,
        const std::vector<SharedPortfolioEntryOrder>& orders,
        const std::vector<SharedPortfolioRegimePoint>& regimes,
        const std::vector<SharedPortfolioFundingPoint>& funding = {},
        SharedPortfolioExecutionConfig config = {}) const {
        SharedPortfolioExecutionResult out;
        out.initialEquity = config.initialEquity;
        out.finalEquity = config.initialEquity;
        const auto fail = [&](const char* message) {
            out.valid = false; out.error = message; return out;
        };
        const std::size_t n = minuteBars.candles.size();
        if (!minuteBars.isValid() || minuteBars.interval != "1m" || n == 0 ||
            !finitePositive(config.initialEquity) ||
            !std::isfinite(config.maxRiskFraction) || config.maxRiskFraction <= 0.0 ||
            config.maxRiskFraction > 1.0 || !finitePositive(config.maxGrossLeverage) ||
            !std::isfinite(config.takerFeeRate) || config.takerFeeRate < 0.0 ||
            config.takerFeeRate > 0.1 || !std::isfinite(config.slippageBps) ||
            config.slippageBps < 0.0 || config.slippageBps >= 10000.0 ||
            !std::isfinite(config.trendTargetRiskReward) ||
            config.trendTargetRiskReward < 0.0 ||
            !std::isfinite(config.trendRegimeExitMinR) ||
            config.trendRegimeExitMinR < 0.0 ||
            !std::isfinite(config.trendRegimeExitMinRShort) ||
            config.trendRegimeExitMinRShort < -1.0)
            return fail("invalid_shared_portfolio_execution_input");

        for (std::size_t i = 0; i < orders.size(); ++i) {
            const auto& o = orders[i];
            const bool validSleeve =
                o.sleeve == SharedPortfolioSleeve::Trend ||
                o.sleeve == SharedPortfolioSleeve::DynamicGrid;
            const bool validSide =
                o.side == SharedPortfolioSide::Long ||
                o.side == SharedPortfolioSide::Short;
            const bool validKind =
                o.kind == SharedPortfolioOrderKind::MarketAtOpen ||
                o.kind == SharedPortfolioOrderKind::Limit;
            if (o.orderId == 0 || o.activationBar >= n ||
                (o.expiryBar != std::numeric_limits<std::size_t>::max() &&
                 (o.expiryBar < o.activationBar || o.expiryBar >= n)) ||
                !validSleeve || !validSide || !validKind ||
                !finitePositive(o.requestedQuantity) ||
                !finitePositive(o.stopPrice) ||
                !std::isfinite(o.targetPrice) || o.targetPrice < 0.0 ||
                !std::isfinite(o.limitPrice) || o.limitPrice < 0.0 ||
                (o.kind == SharedPortfolioOrderKind::Limit && !finitePositive(o.limitPrice)) ||
                (i && (o.activationBar < orders[i - 1].activationBar ||
                       (o.activationBar == orders[i - 1].activationBar &&
                        o.orderId <= orders[i - 1].orderId))))
                return fail("invalid_or_unsorted_shared_entry_orders");
            if (o.side == SharedPortfolioSide::Long) {
                const double entry = o.kind == SharedPortfolioOrderKind::Limit
                    ? o.limitPrice : minuteBars.candles[o.activationBar].open;
                if (o.stopPrice >= entry || (o.targetPrice > 0.0 && o.targetPrice <= entry))
                    return fail("invalid_long_order_geometry");
            } else {
                const double entry = o.kind == SharedPortfolioOrderKind::Limit
                    ? o.limitPrice : minuteBars.candles[o.activationBar].open;
                if (o.stopPrice <= entry || (o.targetPrice > 0.0 && o.targetPrice >= entry))
                    return fail("invalid_short_order_geometry");
            }
            for (std::size_t j = 0; j < i; ++j)
                if (orders[j].orderId == o.orderId)
                    return fail("duplicate_shared_order_id");
        }
        for (std::size_t i = 0; i < regimes.size(); ++i) {
            const auto regime = regimes[i].regime;
            if (regimes[i].executionBar >= n ||
                (regime != market::Regime::Unknown &&
                 regime != market::Regime::Uptrend &&
                 regime != market::Regime::Downtrend &&
                 regime != market::Regime::Range) ||
                (i && regimes[i].executionBar <= regimes[i - 1].executionBar))
                return fail("invalid_shared_regime_schedule");
        }
        for (std::size_t i = 0; i < funding.size(); ++i) {
            const auto it = std::lower_bound(minuteBars.candles.begin(),
                minuteBars.candles.end(), funding[i].timestampMs,
                [](const market::Candle& candle, std::int64_t timestamp) {
                    return candle.openTimeMs < timestamp;
                });
            // Funding settles at its exchange timestamp. If that timestamp
            // falls inside a 1m candle, apply it at the next executable bar
            // open; requiring exact minute alignment would reject valid events.
            if (funding[i].timestampMs < minuteBars.candles.front().openTimeMs ||
                it == minuteBars.candles.end() ||
                !finitePositive(funding[i].markPrice) ||
                !std::isfinite(funding[i].fundingRate) ||
                (i && funding[i].timestampMs <= funding[i - 1].timestampMs))
                return fail("invalid_or_unexecutable_shared_funding_schedule");
        }

        struct Position {
            SharedPortfolioOpenPosition account;
            std::uint64_t sourceOrderId = 0;
            std::size_t entryBar = 0;
            market::Regime entryRegime = market::Regime::Unknown;
            double entryPrice = 0.0, stop = 0.0, target = 0.0;
            double entryFee = 0.0, entrySlippage = 0.0, fundingPaid = 0.0;
            double initialRiskUsdt = 0.0;
            double maxAdversePrice = 0.0, maxFavorablePrice = 0.0;
            SharedPortfolioSignalFeatures signalFeatures;
            bool trendRegimeExitPending = false;
        };
        struct Pending { SharedPortfolioEntryOrder order; bool active = true; };
        std::vector<Position> positions;
        std::vector<Pending> pending;
        SharedPortfolioAccountState account;
        account.realizedEquity = config.initialEquity;
        SharedPortfolioLedger ledger;
        const double slip = config.slippageBps / 10000.0;
        std::size_t orderCursor = 0, regimeCursor = 0, fundingCursor = 0;
        market::Regime currentRegime = market::Regime::Unknown;
        double peakEquity = config.initialEquity;

        auto emit = [&](SharedPortfolioLedgerEvent event) {
            const auto snap = buildSharedPortfolioAccountSnapshot(account);
            if (!snap.valid) return false;
            event.markedEquity = snap.markedEquity;
            if (!ledger.append(std::move(event))) return false;
            return true;
        };
        auto refreshAccount = [&](double mark) {
            account.positions.clear();
            account.positions.reserve(positions.size());
            for (auto& p : positions) if (p.account.quantity > 0.0) {
                p.account.markPrice = mark;
                const double direction = p.account.side == SharedPortfolioSide::Long ? 1.0 : -1.0;
                p.account.unrealizedPnl = direction * p.account.quantity *
                    (mark - p.entryPrice);
                p.account.grossNotional = p.account.quantity * mark;
                account.positions.push_back(p.account);
            }
        };
        auto closePosition = [&](Position& p, std::size_t barIndex, double rawPrice,
                                 const char* reason, bool unwind) {
            const double direction = p.account.side == SharedPortfolioSide::Long ? 1.0 : -1.0;
            const double exit = rawPrice * (direction > 0.0 ? 1.0 - slip : 1.0 + slip);
            const double exitSlippage = p.account.quantity * std::abs(exit - rawPrice);
            const double exitFee = p.account.quantity * exit * config.takerFeeRate;
            const double gross = direction * p.account.quantity * (exit - p.entryPrice);
            account.realizedEquity += gross - exitFee;
            const double fees = p.entryFee + exitFee;
            SharedPortfolioExecutionTrade trade;
            trade.positionId = p.account.positionId; trade.sourceOrderId = p.sourceOrderId;
            trade.sleeve = p.account.sleeve; trade.side = p.account.side;
            trade.entryBar = p.entryBar; trade.exitBar = barIndex;
            trade.quantity = p.account.quantity; trade.entryPrice = p.entryPrice;
            trade.exitPrice = exit; trade.grossPnl = gross;
            trade.entrySlippage = p.entrySlippage;
            trade.exitSlippage = exitSlippage;
            trade.totalSlippage = p.entrySlippage + exitSlippage;
            trade.fees = fees;
            trade.funding = p.fundingPaid;
            trade.netPnl = gross - fees + p.fundingPaid;
            trade.initialStopPrice = p.stop;
            trade.initialRiskUsdt = p.initialRiskUsdt;
            trade.signalFeatures = p.signalFeatures;
            trade.maePrice = p.maxAdversePrice;
            trade.mfePrice = p.maxFavorablePrice;
            const double initialStopDistance = std::abs(p.entryPrice - p.stop);
            if (initialStopDistance > 0.0) {
                trade.maeR = trade.maePrice / initialStopDistance;
                trade.mfeR = trade.mfePrice / initialStopDistance;
            }
            const std::string exitReason(reason);
            const bool stopExit = exitReason == "stop_loss" ||
                exitReason == "both_barriers_stop_first" ||
                exitReason == "entry_bar_stop" ||
                exitReason == "entry_bar_both_stop_first";
            if (stopExit) {
                // rawPrice captures the market gap beyond the stop. Execution
                // slippage is tracked separately in trade.exitSlippage.
                const double adverseBeyondStop = p.account.side == SharedPortfolioSide::Long
                    ? std::max(0.0, p.stop - rawPrice)
                    : std::max(0.0, rawPrice - p.stop);
                trade.stopGapLossUsdt = adverseBeyondStop * p.account.quantity;
            }
            trade.exitReason = reason; out.trades.push_back(trade);
            out.grossPnl += gross; out.totalFees += exitFee;
            out.totalSlippage += trade.totalSlippage;
            if (unwind) ++out.regimeUnwinds;
            SharedPortfolioLedgerEvent event;
            event.timestampMs = std::string(reason) == "end_of_data"
                ? minuteBars.candles[barIndex].closeTimeMs
                : minuteBars.candles[barIndex].openTimeMs;
            event.type = SharedPortfolioEventType::PositionClosed;
            event.sleeve = p.account.sleeve; event.positionId = p.account.positionId;
            event.price = exit; event.quantity = p.account.quantity;
            event.fee = exitFee; event.funding = p.fundingPaid;
            event.realizedPnl = gross; event.reason = reason;
            p.account.quantity = 0.0;
            const double eventMark = std::string(reason) == "end_of_data"
                ? minuteBars.candles[barIndex].close
                : minuteBars.candles[barIndex].open;
            refreshAccount(eventMark);
            return emit(std::move(event));
        };

        const auto regimeExitMinR = [&](const Position& p) {
            if (p.account.side == SharedPortfolioSide::Short &&
                config.trendRegimeExitMinRShort >= 0.0)
                return config.trendRegimeExitMinRShort;
            return config.trendRegimeExitMinR;
        };

        std::uint64_t nextPositionId = 1;
        for (std::size_t barIndex = 0; barIndex < n; ++barIndex) {
            const auto& bar = minuteBars.candles[barIndex];
            // A new H1 grid plan supersedes old resting grid orders. Expiry is
            // inclusive at the revision's actionable 1m open.
            for (auto& p : pending) {
                if (!p.active || p.order.expiryBar > barIndex) continue;
                p.active = false; ++out.cancelledOrders;
                SharedPortfolioLedgerEvent e;
                e.timestampMs = bar.openTimeMs;
                e.type = SharedPortfolioEventType::OrderCancelled;
                e.sleeve = p.order.sleeve; e.orderId = p.order.orderId;
                e.reason = "grid_plan_revision_or_order_expiry";
                refreshAccount(bar.open);
                if (!emit(std::move(e))) return fail("shared_ledger_append_failed");
            }
            while (fundingCursor < funding.size() &&
                   funding[fundingCursor].timestampMs <= bar.openTimeMs) {
                const auto& f = funding[fundingCursor++];
                for (auto& p : positions) if (p.account.quantity > 0.0 &&
                    f.timestampMs >= minuteBars.candles[p.entryBar].openTimeMs) {
                    const double signedQty = p.account.side == SharedPortfolioSide::Long
                        ? p.account.quantity : -p.account.quantity;
                    const double payment = -signedQty * f.markPrice * f.fundingRate;
                    p.fundingPaid += payment; account.realizedEquity += payment;
                    out.totalFunding += payment;
                    refreshAccount(bar.open);
                    SharedPortfolioLedgerEvent e;
                    e.timestampMs = f.timestampMs;
                    e.type = SharedPortfolioEventType::FundingCharged;
                    e.sleeve = p.account.sleeve; e.positionId = p.account.positionId;
                    e.price = f.markPrice; e.quantity = p.account.quantity;
                    e.funding = payment; e.reason = "funding_settled";
                    if (!emit(std::move(e))) return fail("shared_ledger_append_failed");
                }
            }

            while (regimeCursor < regimes.size() &&
                   regimes[regimeCursor].executionBar == barIndex) {
                const auto nextRegime = regimes[regimeCursor++].regime;
                const bool wasRange = currentRegime == market::Regime::Range;
                const bool isRange = nextRegime == market::Regime::Range;
                currentRegime = nextRegime;
                if (wasRange && !isRange) {
                    for (auto& p : pending) if (p.active && p.order.rangeOnly) {
                        p.active = false; ++out.cancelledOrders;
                        SharedPortfolioLedgerEvent e;
                        e.timestampMs = bar.openTimeMs;
                        e.type = SharedPortfolioEventType::OrderCancelled;
                        e.sleeve = SharedPortfolioSleeve::DynamicGrid;
                        e.orderId = p.order.orderId; e.reason = "range_regime_inactive";
                        refreshAccount(bar.open); if (!emit(std::move(e)))
                            return fail("shared_ledger_append_failed");
                    }
                    if (config.unwindGridOnRangeExit) {
                        for (auto& p : positions)
                            if (p.account.quantity > 0.0 &&
                                p.account.sleeve == SharedPortfolioSleeve::DynamicGrid)
                                if (!closePosition(p, barIndex, bar.open,
                                                   "range_regime_unwind", true))
                                    return fail("shared_ledger_append_failed");
                    }
                }
                // Trend inventory is tied to the regime that created it.
                // Close it at the first 1m open where that regime is no longer
                // confirmed; do not carry a long through a Downtrend (or vice versa).
                for (auto& p : positions) {
                    if (p.account.quantity <= 0.0 ||
                        p.account.sleeve != SharedPortfolioSleeve::Trend) continue;
                    if (nextRegime == p.entryRegime) {
                        p.trendRegimeExitPending = false;
                        continue;
                    }
                    if (config.holdTrendUntilBarrier) continue;
                    const double minimumExitR = regimeExitMinR(p);
                    if (minimumExitR > 0.0) {
                        const double direction = p.account.side == SharedPortfolioSide::Long
                            ? 1.0 : -1.0;
                        const double initialRisk = std::abs(p.entryPrice - p.stop);
                        const double favorableAtOpen = direction * (bar.open - p.entryPrice);
                        const bool thresholdReachedAtOpen = initialRisk > 0.0 &&
                            favorableAtOpen >= minimumExitR * initialRisk;
                        if (thresholdReachedAtOpen) {
                            if (!closePosition(p, barIndex, bar.open,
                                    "trend_regime_handoff_after_rr_threshold", true))
                                return fail("shared_ledger_append_failed");
                        } else {
                            p.trendRegimeExitPending = true;
                        }
                        continue;
                    }
                    if (!closePosition(p, barIndex, bar.open,
                                       "trend_regime_handoff", true))
                        return fail("shared_ledger_append_failed");
                }
            }

            // Existing inventory exits before any new entry on this minute.
            for (auto& p : positions) if (p.account.quantity > 0.0) {
                const bool isLong = p.account.side == SharedPortfolioSide::Long;
                p.maxAdversePrice = std::max(p.maxAdversePrice, isLong
                    ? std::max(0.0, p.entryPrice - bar.low)
                    : std::max(0.0, bar.high - p.entryPrice));
                p.maxFavorablePrice = std::max(p.maxFavorablePrice, isLong
                    ? std::max(0.0, bar.high - p.entryPrice)
                    : std::max(0.0, p.entryPrice - bar.low));
                const bool stopHit = isLong
                    ? (bar.open <= p.stop || bar.low <= p.stop)
                    : (bar.open >= p.stop || bar.high >= p.stop);
                const bool targetHit = p.target > 0.0 && (isLong
                    ? (bar.open >= p.target || bar.high >= p.target)
                    : (bar.open <= p.target || bar.low <= p.target));
                const double initialRisk = std::abs(p.entryPrice - p.stop);
                const double minimumExitR = regimeExitMinR(p);
                const double rrExitPrice = isLong
                    ? p.entryPrice + minimumExitR * initialRisk
                    : p.entryPrice - minimumExitR * initialRisk;
                const bool pendingRrExitHit = p.account.sleeve == SharedPortfolioSleeve::Trend &&
                    p.trendRegimeExitPending && minimumExitR > 0.0 &&
                    initialRisk > 0.0 && (isLong
                        ? (bar.open >= rrExitPrice || bar.high >= rrExitPrice)
                        : (bar.open <= rrExitPrice || bar.low <= rrExitPrice));
                if (stopHit || pendingRrExitHit || targetHit) {
                    const double raw = stopHit
                        ? (isLong ? (bar.open <= p.stop ? bar.open : p.stop)
                                  : (bar.open >= p.stop ? bar.open : p.stop))
                        : (pendingRrExitHit
                            ? (isLong ? (bar.open >= rrExitPrice ? bar.open : rrExitPrice)
                                      : (bar.open <= rrExitPrice ? bar.open : rrExitPrice))
                            : (isLong ? (bar.open >= p.target ? bar.open : p.target)
                                      : (bar.open <= p.target ? bar.open : p.target)));
                    const char* reason = stopHit
                        ? (targetHit || pendingRrExitHit
                            ? "both_barriers_stop_first" : "stop_loss")
                        : (pendingRrExitHit
                            ? "trend_regime_handoff_after_rr_threshold" : "take_profit");
                    if (!closePosition(p, barIndex, raw, reason, pendingRrExitHit))
                        return fail("shared_ledger_append_failed");
                }
            }

            while (orderCursor < orders.size() &&
                   orders[orderCursor].activationBar == barIndex) {
                pending.push_back({orders[orderCursor++], true});
                const auto& o = pending.back().order;
                SharedPortfolioLedgerEvent e;
                e.timestampMs = bar.openTimeMs; e.type = SharedPortfolioEventType::OrderPlaced;
                e.sleeve = o.sleeve; e.orderId = o.orderId;
                e.price = o.kind == SharedPortfolioOrderKind::Limit ? o.limitPrice : bar.open;
                e.quantity = o.requestedQuantity; e.reason = "strategy_order";
                refreshAccount(bar.open);
                if (!emit(std::move(e))) return fail("shared_ledger_append_failed");
            }

            for (auto& pendingOrder : pending) {
                if (!pendingOrder.active) continue;
                const auto& o = pendingOrder.order;
                if (o.rangeOnly && currentRegime != market::Regime::Range) {
                    pendingOrder.active = false; ++out.cancelledOrders;
                    SharedPortfolioLedgerEvent e;
                    e.timestampMs = bar.openTimeMs; e.type = SharedPortfolioEventType::OrderCancelled;
                    e.sleeve = o.sleeve; e.orderId = o.orderId;
                    e.reason = "range_not_active";
                    refreshAccount(bar.open); if (!emit(std::move(e)))
                        return fail("shared_ledger_append_failed");
                    continue;
                }
                double rawEntry = bar.open;
                if (o.kind == SharedPortfolioOrderKind::Limit) {
                    const bool touched = o.side == SharedPortfolioSide::Long
                        ? (bar.open <= o.limitPrice || bar.low <= o.limitPrice)
                        : (bar.open >= o.limitPrice || bar.high >= o.limitPrice);
                    if (!touched) continue;
                    rawEntry = o.side == SharedPortfolioSide::Long
                        ? (bar.open <= o.limitPrice ? bar.open : o.limitPrice)
                        : (bar.open >= o.limitPrice ? bar.open : o.limitPrice);
                }
                const double direction = o.side == SharedPortfolioSide::Long ? 1.0 : -1.0;
                const double fill = rawEntry * (direction > 0.0 ? 1.0 + slip : 1.0 - slip);
                // Match the standalone trend portfolio's single-position
                // semantics. Grid levels may coexist, but trend signals cannot
                // pyramid or overlap while a trend position is still open.
                if (o.sleeve == SharedPortfolioSleeve::Trend &&
                    std::any_of(positions.begin(), positions.end(),
                        [](const Position& position) {
                            return position.account.quantity > 0.0 &&
                                   position.account.sleeve == SharedPortfolioSleeve::Trend;
                        })) {
                    pendingOrder.active = false;
                    ++out.rejectedEntries;
                    SharedPortfolioLedgerEvent e;
                    e.timestampMs = bar.openTimeMs;
                    e.type = SharedPortfolioEventType::SignalRejected;
                    e.sleeve = o.sleeve; e.orderId = o.orderId;
                    e.price = fill; e.quantity = o.requestedQuantity;
                    e.reason = "trend_position_already_open";
                    refreshAccount(bar.open);
                    if (!emit(std::move(e)))
                        return fail("shared_ledger_append_failed");
                    continue;
                }
                if ((direction > 0.0 && (o.stopPrice >= fill ||
                     (o.targetPrice > 0.0 && o.targetPrice <= fill))) ||
                    (direction < 0.0 && (o.stopPrice <= fill ||
                     (o.targetPrice > 0.0 && o.targetPrice >= fill)))) {
                    pendingOrder.active = false; ++out.rejectedEntries;
                    continue;
                }
                const double stopFill = o.stopPrice *
                    (direction > 0.0 ? 1.0 - slip : 1.0 + slip);
                const double riskPerUnit = std::abs(fill - stopFill) +
                    (fill + stopFill) * config.takerFeeRate;
                const double notionalPerUnit = fill;
                refreshAccount(bar.open);
                const auto snapshot = buildSharedPortfolioAccountSnapshot(account);
                if (!snapshot.valid) return fail("invalid_shared_account_snapshot");
                SharedPortfolioRiskSnapshot risk{snapshot.markedEquity,
                    snapshot.openStopRisk, snapshot.openGrossNotional};
                SharedPortfolioRiskBudgetConfig limits{
                    config.maxRiskFraction, config.maxGrossLeverage};
                const auto assessment = assessSharedPortfolioEntry(
                    risk, limits, o.requestedQuantity, riskPerUnit, notionalPerUnit);
                pendingOrder.active = false;
                if (!assessment.valid || !assessment.accepted) {
                    ++out.rejectedEntries;
                    SharedPortfolioLedgerEvent e;
                    e.timestampMs = bar.openTimeMs; e.type = SharedPortfolioEventType::SignalRejected;
                    e.sleeve = o.sleeve; e.orderId = o.orderId;
                    e.price = fill; e.quantity = o.requestedQuantity;
                    e.reason = "shared_risk_or_notional_budget_exhausted";
                    if (!emit(std::move(e))) return fail("shared_ledger_append_failed");
                    continue;
                }
                Position p;
                p.account.positionId = nextPositionId++;
                p.account.sleeve = o.sleeve; p.account.side = o.side;
                p.account.quantity = assessment.approvedQuantity;
                p.account.markPrice = fill;
                p.account.stopRisk = assessment.candidateRisk;
                p.account.grossNotional = assessment.candidateNotional;
                p.sourceOrderId = o.orderId; p.entryBar = barIndex;
                p.entryRegime = currentRegime;
                p.entryPrice = fill; p.stop = o.stopPrice;
                p.target = o.sleeve == SharedPortfolioSleeve::Trend &&
                    config.trendTargetRiskReward > 0.0
                    ? (direction > 0.0
                        ? fill + config.trendTargetRiskReward * (fill - o.stopPrice)
                        : fill - config.trendTargetRiskReward * (o.stopPrice - fill))
                    : o.targetPrice;
                p.initialRiskUsdt = assessment.approvedQuantity * riskPerUnit;
                p.signalFeatures = o.signalFeatures;
                p.entrySlippage = assessment.approvedQuantity * std::abs(fill - rawEntry);
                p.entryFee = assessment.candidateNotional * config.takerFeeRate;
                account.realizedEquity -= p.entryFee;
                out.totalFees += p.entryFee;
                positions.push_back(p); ++out.acceptedEntries;
                pendingOrder.active = false;
                refreshAccount(fill);
                SharedPortfolioLedgerEvent e;
                e.timestampMs = bar.openTimeMs; e.type = SharedPortfolioEventType::PositionOpened;
                e.sleeve = o.sleeve; e.orderId = o.orderId;
                e.positionId = p.account.positionId; e.price = fill;
                e.quantity = p.account.quantity; e.fee = p.entryFee;
                e.reason = "shared_budget_approved";
                if (!emit(std::move(e))) return fail("shared_ledger_append_failed");
                auto& opened = positions.back();
                opened.maxAdversePrice = direction > 0.0
                    ? std::max(0.0, opened.entryPrice - bar.low)
                    : std::max(0.0, bar.high - opened.entryPrice);
                opened.maxFavorablePrice = direction > 0.0
                    ? std::max(0.0, bar.high - opened.entryPrice)
                    : std::max(0.0, opened.entryPrice - bar.low);
                const bool sameBarStop = direction > 0.0
                    ? bar.low <= opened.stop : bar.high >= opened.stop;
                const bool sameBarTarget = opened.target > 0.0 && (direction > 0.0
                    ? bar.high >= opened.target : bar.low <= opened.target);
                if (sameBarStop || sameBarTarget) {
                    const double raw = sameBarStop ? opened.stop : opened.target;
                    if (!closePosition(opened, barIndex, raw,
                        sameBarStop ? (sameBarTarget ? "entry_bar_both_stop_first" : "entry_bar_stop")
                                    : "entry_bar_target", false))
                        return fail("shared_ledger_append_failed");
                }
            }

            // Drop inactive orders and closed positions after the minute is
            // fully processed. Keeping historical objects in these hot-path
            // vectors would turn long replays into quadratic scans.
            pending.erase(std::remove_if(pending.begin(), pending.end(),
                [](const Pending& item) { return !item.active; }), pending.end());
            positions.erase(std::remove_if(positions.begin(), positions.end(),
                [](const Position& item) { return item.account.quantity <= 0.0; }),
                positions.end());

            refreshAccount(bar.close);
            const auto marked = buildSharedPortfolioAccountSnapshot(account);
            if (!marked.valid) return fail("invalid_marked_shared_account");
            peakEquity = std::max(peakEquity, marked.markedEquity);
            if (peakEquity > 0.0)
                out.maxDrawdown = std::max(out.maxDrawdown,
                    (peakEquity - marked.markedEquity) / peakEquity);
        }

        // End-of-data settlement is explicit and uses the final close.
        for (auto& p : positions) if (p.account.quantity > 0.0)
            if (!closePosition(p, n - 1, minuteBars.candles.back().close,
                               "end_of_data", false))
                return fail("shared_ledger_append_failed");
        for (auto& p : pending) if (p.active) {
            p.active = false; ++out.cancelledOrders;
            SharedPortfolioLedgerEvent e;
            e.timestampMs = minuteBars.candles.back().closeTimeMs;
            e.type = SharedPortfolioEventType::OrderCancelled;
            e.sleeve = p.order.sleeve; e.orderId = p.order.orderId;
            e.reason = "end_of_data";
            refreshAccount(minuteBars.candles.back().close);
            if (!emit(std::move(e))) return fail("shared_ledger_append_failed");
        }
        out.finalEquity = account.realizedEquity;
        out.netPnl = out.finalEquity - out.initialEquity;
        out.ledger = ledger.events();
        out.valid = finitePositive(out.finalEquity) &&
            std::isfinite(out.netPnl) && std::isfinite(out.totalFees) &&
            std::isfinite(out.totalSlippage) && std::isfinite(out.totalFunding) &&
            std::isfinite(out.maxDrawdown);
        if (!out.valid) out.error = "non_finite_shared_portfolio_result";
        return out;
    }

private:
    static bool finitePositive(double value) {
        return std::isfinite(value) && value > 0.0;
    }
};

} // namespace research
