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
    // False keeps stopPrice as a sizing/diagnostic reference only; no stop is executed.
    bool protectiveStopEnabled = true;
    // Sparrow positions exit on their own event stream, not regime handoff.
    bool closeOnRegimeChange = true;
    bool roiScheduleEnabled = false;
    double roi0 = 0.0;
    double roi20 = 0.0;
    double roi30 = 0.0;
    double roi60 = 0.0;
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

struct SharedPortfolioStrategyExitEvent {
    std::size_t executionBar = 0;
    SharedPortfolioSleeve sleeve = SharedPortfolioSleeve::Trend;
    SharedPortfolioSide side = SharedPortfolioSide::Long;
    std::string reason = "strategy_exit";
    bool onlyIfProfitable = false;
};

struct SharedPortfolioExecutionConfig {
    double initialEquity = 10000.0;
    double maxRiskFraction = 0.01;
    double maxGrossLeverage = 1.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
    // Research-only: delay the original Trend stop by N executable 1m bars.
    std::size_t trendStopActivationDelayMinutes = 0;
    // Optional emergency cap during the delay, measured in original stop R.
    // Zero disables it; enabled values must be >= 1R.
    double trendStopDelayEmergencyRiskMultiple = 0.0;
    // Optional trailing profit protection for Trend positions. Activation and
    // trail distance are measured in multiples of the original stop risk.
    // Zero activation disables trailing; otherwise 0 < distance < activation.
    // Common fallback plus optional side-specific overrides. A side override
    // is enabled only when its activation value is positive.
    double trendTrailingActivationR = 0.0;
    double trendTrailingDistanceR = 0.0;
    double trendTrailingLongActivationR = 0.0;
    double trendTrailingLongDistanceR = 0.0;
    double trendTrailingShortActivationR = 0.0;
    double trendTrailingShortDistanceR = 0.0;
    bool unwindGridOnRangeExit = true;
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
        SharedPortfolioExecutionConfig config = {},
        const std::vector<SharedPortfolioStrategyExitEvent>& strategyExits = {}) const {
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
            !std::isfinite(config.trendStopDelayEmergencyRiskMultiple) ||
            config.trendStopDelayEmergencyRiskMultiple < 0.0 ||
            (config.trendStopDelayEmergencyRiskMultiple > 0.0 &&
             config.trendStopDelayEmergencyRiskMultiple < 1.0) ||
            config.trendStopDelayEmergencyRiskMultiple > 10.0 ||
            !std::isfinite(config.trendTrailingActivationR) ||
            !std::isfinite(config.trendTrailingDistanceR) ||
            !std::isfinite(config.trendTrailingLongActivationR) ||
            !std::isfinite(config.trendTrailingLongDistanceR) ||
            !std::isfinite(config.trendTrailingShortActivationR) ||
            !std::isfinite(config.trendTrailingShortDistanceR) ||
            config.trendTrailingActivationR < 0.0 ||
            config.trendTrailingDistanceR < 0.0 ||
            config.trendTrailingLongActivationR < 0.0 ||
            config.trendTrailingLongDistanceR < 0.0 ||
            config.trendTrailingShortActivationR < 0.0 ||
            config.trendTrailingShortDistanceR < 0.0 ||
            (config.trendTrailingActivationR == 0.0 &&
             config.trendTrailingDistanceR != 0.0) ||
            (config.trendTrailingActivationR > 0.0 &&
             (config.trendTrailingDistanceR <= 0.0 ||
              config.trendTrailingDistanceR >= config.trendTrailingActivationR)) ||
            (config.trendTrailingLongActivationR == 0.0 &&
             config.trendTrailingLongDistanceR != 0.0) ||
            (config.trendTrailingLongActivationR > 0.0 &&
             (config.trendTrailingLongDistanceR <= 0.0 ||
              config.trendTrailingLongDistanceR >= config.trendTrailingLongActivationR)) ||
            (config.trendTrailingShortActivationR == 0.0 &&
             config.trendTrailingShortDistanceR != 0.0) ||
            (config.trendTrailingShortActivationR > 0.0 &&
             (config.trendTrailingShortDistanceR <= 0.0 ||
              config.trendTrailingShortDistanceR >= config.trendTrailingShortActivationR)) ||
            config.trendTrailingActivationR > 10.0 ||
            config.trendTrailingLongActivationR > 10.0 ||
            config.trendTrailingShortActivationR > 10.0)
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
                (o.roiScheduleEnabled &&
                 (!std::isfinite(o.roi0) || !std::isfinite(o.roi20) ||
                  !std::isfinite(o.roi30) || !std::isfinite(o.roi60) ||
                  o.roi0 <= 0.0 || o.roi20 <= 0.0 || o.roi30 <= 0.0 ||
                  o.roi60 <= 0.0 || o.roi0 < o.roi20 ||
                  o.roi20 < o.roi30 || o.roi30 < o.roi60)) ||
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
        for (std::size_t i = 0; i < strategyExits.size(); ++i) {
            const auto& event = strategyExits[i];
            if (event.executionBar >= n || event.reason.empty() ||
                event.sleeve != SharedPortfolioSleeve::Trend ||
                (event.side != SharedPortfolioSide::Long &&
                 event.side != SharedPortfolioSide::Short) ||
                (i && event.executionBar < strategyExits[i - 1].executionBar))
                return fail("invalid_or_unsorted_strategy_exit_events");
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
            double emergencyStop = 0.0;
            double activeStop = 0.0;
            std::size_t stopActivationBar = 0;
            bool protectiveStopEnabled = true;
            bool closeOnRegimeChange = true;
            bool roiScheduleEnabled = false;
            double roi0 = 0.0, roi20 = 0.0, roi30 = 0.0, roi60 = 0.0;
        };
        struct Pending { SharedPortfolioEntryOrder order; bool active = true; };
        std::vector<Position> positions;
        std::vector<Pending> pending;
        SharedPortfolioAccountState account;
        account.realizedEquity = config.initialEquity;
        SharedPortfolioLedger ledger;
        const double slip = config.slippageBps / 10000.0;
        std::size_t orderCursor = 0, regimeCursor = 0, fundingCursor = 0;
        std::size_t strategyExitCursor = 0;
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
            trade.maePrice = p.maxAdversePrice;
            trade.mfePrice = p.maxFavorablePrice;
            const double initialStopDistance = std::abs(p.entryPrice - p.stop);
            if (initialStopDistance > 0.0) {
                trade.maeR = trade.maePrice / initialStopDistance;
                trade.mfeR = trade.mfePrice / initialStopDistance;
            }
            const std::string exitReason(reason);
            const bool emergencyStopExit = exitReason == "delay_emergency_stop";
            const bool trailingStopExit = exitReason == "trailing_take_profit";
            const bool stopExit = exitReason == "stop_loss" ||
                exitReason == "both_barriers_stop_first" ||
                exitReason == "entry_bar_stop" ||
                exitReason == "entry_bar_both_stop_first" ||
                emergencyStopExit || trailingStopExit;
            if (stopExit) {
                // rawPrice captures the market gap beyond the active stop.
                // Execution slippage is tracked separately in trade.exitSlippage.
                const double stopReference = emergencyStopExit ? p.emergencyStop
                    : (trailingStopExit ? p.activeStop : p.stop);
                const double adverseBeyondStop = p.account.side == SharedPortfolioSide::Long
                    ? std::max(0.0, stopReference - rawPrice)
                    : std::max(0.0, rawPrice - stopReference);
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
                    if (p.closeOnRegimeChange && nextRegime != p.entryRegime) {
                        if (!closePosition(p, barIndex, bar.open,
                                           "trend_regime_handoff", true))
                            return fail("shared_ledger_append_failed");
                    }
                }
            }

            // Strategy exits are explicit causal events and execute at this 1m open.
            while (strategyExitCursor < strategyExits.size() &&
                   strategyExits[strategyExitCursor].executionBar == barIndex) {
                const auto& event = strategyExits[strategyExitCursor++];
                for (auto& p : positions) {
                    if (p.account.quantity <= 0.0 ||
                        p.account.sleeve != event.sleeve ||
                        p.account.side != event.side) continue;
                    if (event.onlyIfProfitable) {
                        const double direction = p.account.side == SharedPortfolioSide::Long
                            ? 1.0 : -1.0;
                        const double expectedExit = bar.open *
                            (direction > 0.0 ? 1.0 - slip : 1.0 + slip);
                        const double expectedFee = p.account.quantity *
                            expectedExit * config.takerFeeRate;
                        const double expectedNet = direction * p.account.quantity *
                            (expectedExit - p.entryPrice) - p.entryFee -
                            expectedFee + p.fundingPaid;
                        if (expectedNet <= 0.0) continue;
                    }
                    if (!closePosition(p, barIndex, bar.open,
                                       event.reason.c_str(), false))
                        return fail("shared_ledger_append_failed");
                }
            }

            // Existing inventory exits before any new entry on this minute.
            for (auto& p : positions) if (p.account.quantity > 0.0) {
                const bool isLong = p.account.side == SharedPortfolioSide::Long;
                const double priorMfePrice = p.maxFavorablePrice;
                p.maxAdversePrice = std::max(p.maxAdversePrice, isLong
                    ? std::max(0.0, p.entryPrice - bar.low)
                    : std::max(0.0, bar.high - p.entryPrice));
                p.maxFavorablePrice = std::max(p.maxFavorablePrice, isLong
                    ? std::max(0.0, bar.high - p.entryPrice)
                    : std::max(0.0, p.entryPrice - bar.low));

                const double initialStopDistance = std::abs(p.entryPrice - p.stop);
                const double trailingActivationR = isLong
                    ? (config.trendTrailingLongActivationR > 0.0
                        ? config.trendTrailingLongActivationR
                        : config.trendTrailingActivationR)
                    : (config.trendTrailingShortActivationR > 0.0
                        ? config.trendTrailingShortActivationR
                        : config.trendTrailingActivationR);
                const double trailingDistanceR = isLong
                    ? (config.trendTrailingLongActivationR > 0.0
                        ? config.trendTrailingLongDistanceR
                        : config.trendTrailingDistanceR)
                    : (config.trendTrailingShortActivationR > 0.0
                        ? config.trendTrailingShortDistanceR
                        : config.trendTrailingDistanceR);
                bool trailingStopActive = false;
                double trailingStop = p.stop;
                if (p.protectiveStopEnabled &&
                    p.account.sleeve == SharedPortfolioSleeve::Trend &&
                    trailingActivationR > 0.0 &&
                    initialStopDistance > 0.0 &&
                    priorMfePrice >= trailingActivationR * initialStopDistance) {
                    trailingStopActive = true;
                    const double lockDistance = trailingDistanceR * initialStopDistance;
                    trailingStop = isLong
                        ? p.entryPrice + priorMfePrice - lockDistance
                        : p.entryPrice - priorMfePrice + lockDistance;
                }

                const bool originalStopActive = p.protectiveStopEnabled &&
                    (p.account.sleeve != SharedPortfolioSleeve::Trend ||
                    barIndex >= p.stopActivationBar);
                const bool emergencyStopActive = p.protectiveStopEnabled &&
                    p.account.sleeve == SharedPortfolioSleeve::Trend &&
                    !originalStopActive && p.emergencyStop > 0.0;
                double activeStop = originalStopActive ? p.stop : p.emergencyStop;
                if (!originalStopActive && !emergencyStopActive)
                    activeStop = trailingStop;
                if (trailingStopActive)
                    activeStop = isLong ? std::max(activeStop, trailingStop)
                                        : std::min(activeStop, trailingStop);
                p.activeStop = activeStop;
                const bool stopActive = p.protectiveStopEnabled &&
                    (originalStopActive || emergencyStopActive || trailingStopActive);
                const bool stopHit = stopActive && (isLong
                    ? (bar.open <= activeStop || bar.low <= activeStop)
                    : (bar.open >= activeStop || bar.high >= activeStop));
                const bool emergencyStopHit = stopHit && emergencyStopActive &&
                    activeStop == p.emergencyStop;
                const bool trailingStopHit = stopHit && trailingStopActive &&
                    activeStop == trailingStop && activeStop != p.stop;
                double activeTarget = p.target;
                bool roiTargetActive = false;
                if (p.roiScheduleEnabled) {
                    const auto heldMinutes = static_cast<std::size_t>(
                        std::max<std::int64_t>(0, bar.openTimeMs -
                            minuteBars.candles[p.entryBar].openTimeMs) / 60000);
                    const double roi = heldMinutes < 20 ? p.roi0
                        : (heldMinutes < 30 ? p.roi20
                           : (heldMinutes < 60 ? p.roi30 : p.roi60));
                    // Freqtrade ROI is net trade profit, not raw price move.
                    // Solve for the raw trigger that still meets the ROI after
                    // entry/exit fees, execution slippage and funding paid so far.
                    const double netTargetPerUnit = p.entryPrice * (1.0 + roi) +
                        p.entryFee / p.account.quantity -
                        p.fundingPaid / p.account.quantity;
                    const double executionFactor = (1.0 - slip) *
                        (1.0 - config.takerFeeRate);
                    if (!(executionFactor > 0.0) || !std::isfinite(netTargetPerUnit))
                        return fail("invalid_roi_target_geometry");
                    activeTarget = netTargetPerUnit / executionFactor;
                    roiTargetActive = true;
                }
                const bool targetHit = activeTarget > 0.0 && (isLong
                    ? (bar.open >= activeTarget || bar.high >= activeTarget)
                    : (bar.open <= activeTarget || bar.low <= activeTarget));
                if (stopHit || targetHit) {
                    const double raw = stopHit
                        ? (isLong ? (bar.open <= activeStop ? bar.open : activeStop)
                                  : (bar.open >= activeStop ? bar.open : activeStop))
                        : (isLong ? (bar.open >= activeTarget ? bar.open : activeTarget)
                                  : (bar.open <= activeTarget ? bar.open : activeTarget));
                    const char* exitReason = emergencyStopHit
                        ? "delay_emergency_stop"
                        : (trailingStopHit ? "trailing_take_profit"
                           : (stopHit ? (targetHit ? "both_barriers_stop_first" : "stop_loss")
                                      : (roiTargetActive ? "roi_take_profit" : "take_profit")));
                    if (!closePosition(p, barIndex, raw, exitReason, false))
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
                p.entryPrice = fill; p.stop = o.stopPrice; p.target = o.targetPrice;
                p.activeStop = o.stopPrice;
                p.protectiveStopEnabled = o.protectiveStopEnabled;
                p.closeOnRegimeChange = o.closeOnRegimeChange;
                p.roiScheduleEnabled = o.roiScheduleEnabled;
                p.roi0 = o.roi0; p.roi20 = o.roi20;
                p.roi30 = o.roi30; p.roi60 = o.roi60;
                p.initialRiskUsdt = assessment.approvedQuantity * riskPerUnit;
                p.stopActivationBar = barIndex +
                    (o.sleeve == SharedPortfolioSleeve::Trend
                        ? config.trendStopActivationDelayMinutes : 0U);
                if (o.sleeve == SharedPortfolioSleeve::Trend &&
                    config.trendStopDelayEmergencyRiskMultiple > 0.0) {
                    const double initialRiskDistance = std::abs(fill - o.stopPrice);
                    p.emergencyStop = fill - direction * initialRiskDistance *
                        config.trendStopDelayEmergencyRiskMultiple;
                }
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
                const bool sameBarOriginalStop = opened.protectiveStopEnabled &&
                    barIndex >= opened.stopActivationBar &&
                    (direction > 0.0 ? bar.low <= opened.stop : bar.high >= opened.stop);
                const bool sameBarEmergencyStop = opened.protectiveStopEnabled &&
                    barIndex < opened.stopActivationBar &&
                    opened.emergencyStop > 0.0 &&
                    (direction > 0.0 ? bar.low <= opened.emergencyStop
                                     : bar.high >= opened.emergencyStop);
                const bool sameBarStop = sameBarOriginalStop || sameBarEmergencyStop;
                const double sameBarRoiTarget = opened.roiScheduleEnabled
                    ? (opened.entryPrice * (1.0 + opened.roi0) +
                       opened.entryFee / opened.account.quantity) /
                      ((1.0 - slip) * (1.0 - config.takerFeeRate))
                    : 0.0;
                const bool sameBarTarget = (opened.target > 0.0 && (direction > 0.0
                    ? bar.high >= opened.target : bar.low <= opened.target)) ||
                    (sameBarRoiTarget > 0.0 && direction > 0.0 &&
                     bar.high >= sameBarRoiTarget);
                if (sameBarStop || sameBarTarget) {
                    const double activeStop = sameBarEmergencyStop
                        ? opened.emergencyStop : opened.stop;
                    const double raw = sameBarStop ? activeStop
                        : (opened.roiScheduleEnabled ? sameBarRoiTarget : opened.target);
                    const char* exitReason = sameBarEmergencyStop
                        ? "delay_emergency_stop"
                        : (sameBarStop
                            ? (sameBarTarget ? "entry_bar_both_stop_first" : "entry_bar_stop")
                            : (opened.roiScheduleEnabled ? "roi_take_profit" : "entry_bar_target"));
                    if (!closePosition(opened, barIndex, raw, exitReason, false))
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
