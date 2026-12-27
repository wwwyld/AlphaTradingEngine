#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>

namespace research {

enum class LedgerResult { Applied, Duplicate, InvalidInput, UnsupportedSymbol };
enum class RiskMode { Active, ReduceOnly, Paused, Liquidating, Halted };
enum class RiskCheckResult {
    Approved, InvalidInput, ExposureLimit, StopRiskLimit,
    ReduceOnlyViolation, TradingPaused
};

struct ResearchLedgerConfig {
    std::string symbol = "BTCUSDT";
    double maxLeverage = 1.0;
    double maintenanceMarginRate = 0.005;
    double closeTakerFeeRate = 0.0005;
    double closeSlippageBps = 2.0;
    double maxRiskFraction = 0.01;
};

struct ResearchFill {
    std::string fillId;
    std::string orderId;
    std::string symbol = "BTCUSDT";
    std::int64_t timestamp = 0;
    double quantity = 0.0;
    double price = 0.0;
    double feeAmount = 0.0;
    bool isBuy = true;
    bool isMaker = false;
};

struct LedgerFundingEvent {
    std::string eventId;
    std::int64_t timestamp = 0;
    double rate = 0.0; // Positive rate: longs pay shorts.
};

struct ResearchAccountSnapshot {
    double walletBalance = 0.0;
    double signedPositionQty = 0.0;
    double averageEntryPrice = 0.0;
    double markPrice = 0.0;
    double realizedTradingPnL = 0.0;
    double unrealizedPnL = 0.0;
    double totalTradingFees = 0.0;
    double cumulativeFunding = 0.0;
    double equity = 0.0;
    double grossNotional = 0.0;
    double initialMargin = 0.0;
    double maintenanceMargin = 0.0;
    double availableBalance = 0.0;
    double liquidationEquity = 0.0;
    double grossExposureRatio = 0.0;
};

class ResearchAccountLedger {
public:
    explicit ResearchAccountLedger(double initialWalletBalance,
                                   ResearchLedgerConfig config = {})
        : config_(std::move(config))
    {
        if (!std::isfinite(initialWalletBalance) || initialWalletBalance <= 0.0 ||
            !validConfig(config_)) return;
        state_.walletBalance = initialWalletBalance;
        state_.equity = initialWalletBalance;
        state_.availableBalance = initialWalletBalance;
        state_.liquidationEquity = initialWalletBalance;
        valid_ = true;
    }

    bool valid() const { return valid_; }

    RiskMode riskMode() const { return riskMode_; }

    const ResearchLedgerConfig& config() const { return config_; }

    // Operator-controlled modes may be entered at any time, but Active can
    // only be restored after margin health has recovered.
    bool setRiskMode(RiskMode mode)
    {
        if (!valid_) return false;
        if (mode == RiskMode::Active) {
            const bool healthy = state_.equity > state_.maintenanceMargin &&
                state_.availableBalance >= 0.0 &&
                state_.liquidationEquity > state_.maintenanceMargin;
            if (!healthy) return false;
        }
        riskMode_ = mode;
        return true;
    }

    // Pre-trade check only. Actual fills must always be recorded, even if
    // execution causes the account to breach a configured limit.
    RiskCheckResult checkOrderRisk(double signedOrderQty,
                                   double expectedPrice,
                                   double stopPrice,
                                   bool reduceOnly = false) const
    {
        if (!valid_ || !std::isfinite(signedOrderQty) ||
            !std::isfinite(expectedPrice) || !std::isfinite(stopPrice) ||
            signedOrderQty == 0.0 || expectedPrice <= 0.0 || stopPrice <= 0.0)
            return RiskCheckResult::InvalidInput;

        if (riskMode_ == RiskMode::Paused || riskMode_ == RiskMode::Halted)
            return RiskCheckResult::TradingPaused;

        const double oldQty = state_.signedPositionQty;
        const double projectedQty = oldQty + signedOrderQty;
        if (!std::isfinite(projectedQty))
            return RiskCheckResult::InvalidInput;

        const bool samePositionSide =
            (oldQty > 0.0 && projectedQty > 0.0) ||
            (oldQty < 0.0 && projectedQty < 0.0);
        const bool strictlyReduces =
            std::abs(projectedQty) < std::abs(oldQty) &&
            (projectedQty == 0.0 || samePositionSide);

        if (reduceOnly || riskMode_ == RiskMode::ReduceOnly ||
            riskMode_ == RiskMode::Liquidating) {
            return strictlyReduces ? RiskCheckResult::Approved
                                   : RiskCheckResult::ReduceOnlyViolation;
        }

        if (riskMode_ != RiskMode::Active)
            return RiskCheckResult::TradingPaused;
        if (state_.equity <= 0.0)
            return RiskCheckResult::InvalidInput;

        const double entrySlip = config_.closeSlippageBps / 10000.0;
        const double adverseExpectedPrice = expectedPrice *
            (signedOrderQty > 0.0 ? 1.0 + entrySlip : 1.0 - entrySlip);
        const double projectedNotional =
            std::abs(projectedQty * adverseExpectedPrice);
        const double estimatedEntryFee =
            projectedNotional * config_.closeTakerFeeRate;
        const double maxNotional =
            (state_.equity - estimatedEntryFee) * config_.maxLeverage;
        if (!std::isfinite(projectedNotional) ||
            !std::isfinite(estimatedEntryFee) || !std::isfinite(maxNotional) ||
            maxNotional <= 0.0 || projectedNotional > maxNotional)
            return RiskCheckResult::ExposureLimit;

        if (projectedQty == 0.0) return RiskCheckResult::Approved;

        double projectedEntry = expectedPrice;
        if ((oldQty > 0.0 && signedOrderQty > 0.0) ||
            (oldQty < 0.0 && signedOrderQty < 0.0)) {
            const double projectedAbsQty = std::abs(projectedQty);
            const double oldWeight = std::abs(oldQty) / projectedAbsQty;
            const double orderWeight = std::abs(signedOrderQty) / projectedAbsQty;
            projectedEntry =
                oldWeight * state_.averageEntryPrice + orderWeight * expectedPrice;
        } else if (samePositionSide &&
                   std::abs(projectedQty) < std::abs(oldQty)) {
            projectedEntry = state_.averageEntryPrice;
        }
        if (!std::isfinite(projectedEntry) || projectedEntry <= 0.0)
            return RiskCheckResult::InvalidInput;

        const bool isLong = projectedQty > 0.0;
        if ((isLong && stopPrice >= projectedEntry) ||
            (!isLong && stopPrice <= projectedEntry))
            return RiskCheckResult::InvalidInput;

        const double stopNotional = std::abs(projectedQty * stopPrice);
        const double entryNotional = std::abs(projectedQty * projectedEntry);
        const double priceLoss = std::abs(projectedQty) *
                                 std::abs(projectedEntry - stopPrice);
        const double combinedNotional = entryNotional + stopNotional;
        const double fees = combinedNotional * config_.closeTakerFeeRate;
        const double slippage =
            combinedNotional * (config_.closeSlippageBps / 10000.0);
        const double estimatedRisk = priceLoss + fees + slippage;
        const double riskBudget = state_.equity * config_.maxRiskFraction;
        if (!std::isfinite(stopNotional) || !std::isfinite(entryNotional) ||
            !std::isfinite(priceLoss) || !std::isfinite(combinedNotional) ||
            !std::isfinite(fees) || !std::isfinite(slippage) ||
            !std::isfinite(estimatedRisk) || !std::isfinite(riskBudget))
            return RiskCheckResult::InvalidInput;

        return estimatedRisk <= riskBudget
            ? RiskCheckResult::Approved : RiskCheckResult::StopRiskLimit;
    }

    LedgerResult applyFill(const ResearchFill& fill)
    {
        if (!valid_ || fill.fillId.empty() || fill.orderId.empty() ||
            fill.symbol.empty() || fill.timestamp <= 0 || !std::isfinite(fill.quantity) ||
            !std::isfinite(fill.price) || !std::isfinite(fill.feeAmount) ||
            fill.quantity <= 0.0 || fill.price <= 0.0 || fill.feeAmount < 0.0)
            return LedgerResult::InvalidInput;
        if (fill.symbol != config_.symbol) return LedgerResult::UnsupportedSymbol;
        if (appliedFillIds_.count(fill.fillId) != 0) return LedgerResult::Duplicate;
        if (fill.timestamp < lastLedgerEventTimestamp_)
            return LedgerResult::InvalidInput;

        const double signedFillQty = fill.isBuy ? fill.quantity : -fill.quantity;
        const double oldQty = state_.signedPositionQty;
        const double newQty = oldQty + signedFillQty;
        double realizedDelta = 0.0;

        const bool closesLong = oldQty > 0.0 && signedFillQty < 0.0;
        const bool closesShort = oldQty < 0.0 && signedFillQty > 0.0;
        if (closesLong || closesShort) {
            const double closedQty = std::min(std::abs(oldQty), fill.quantity);
            realizedDelta = closesLong
                ? closedQty * (fill.price - state_.averageEntryPrice)
                : closedQty * (state_.averageEntryPrice - fill.price);
        }

        const double newWallet = state_.walletBalance + realizedDelta - fill.feeAmount;
        if (!std::isfinite(newQty) || !std::isfinite(realizedDelta) ||
            !std::isfinite(newWallet) ||
            !std::isfinite(state_.realizedTradingPnL + realizedDelta) ||
            !std::isfinite(state_.totalTradingFees + fill.feeAmount))
            return LedgerResult::InvalidInput;

        double newAverageEntryPrice = state_.averageEntryPrice;
        const double normalizedNewQty = std::abs(newQty) <= 1e-12 ? 0.0 : newQty;
        if (oldQty == 0.0 ||
            (oldQty > 0.0 && signedFillQty > 0.0) ||
            (oldQty < 0.0 && signedFillQty < 0.0)) {
            newAverageEntryPrice = normalizedNewQty == 0.0 ? 0.0 :
                (std::abs(oldQty) * state_.averageEntryPrice +
                 fill.quantity * fill.price) / std::abs(newQty);
        } else if (normalizedNewQty == 0.0) {
            newAverageEntryPrice = 0.0;
        } else if ((oldQty > 0.0 && newQty < 0.0) ||
                   (oldQty < 0.0 && newQty > 0.0)) {
            newAverageEntryPrice = fill.price;
        }

        // Validate the complete candidate snapshot before changing any ledger state.
        const double candidateMark = state_.markPrice > 0.0
            ? state_.markPrice : fill.price;
        const double candidateGross = std::abs(normalizedNewQty * candidateMark);
        const double candidateUnrealized = normalizedNewQty == 0.0 ? 0.0 :
            normalizedNewQty * (candidateMark - newAverageEntryPrice);
        const double candidateEquity = newWallet + candidateUnrealized;
        const double candidateInitialMargin = candidateGross / config_.maxLeverage;
        const double candidateMaintenanceMargin =
            candidateGross * config_.maintenanceMarginRate;
        const double candidateAvailable = candidateEquity - candidateInitialMargin;
        const double adverseMove =
            candidateMark * (config_.closeSlippageBps / 10000.0);
        const double candidateClosePrice = normalizedNewQty > 0.0
            ? candidateMark - adverseMove : candidateMark + adverseMove;
        const double candidateCloseFee =
            std::abs(normalizedNewQty * candidateClosePrice) *
            config_.closeTakerFeeRate;
        const double candidateSlippageCost =
            std::abs(normalizedNewQty) * adverseMove;
        const double candidateLiquidationEquity =
            candidateEquity - candidateCloseFee - candidateSlippageCost;
        const double candidateExposureRatio = candidateEquity > 0.0
            ? candidateGross / candidateEquity
            : (candidateGross > 0.0 ? INFINITY : 0.0);

        if (!std::isfinite(newAverageEntryPrice) ||
            !std::isfinite(candidateGross) ||
            !std::isfinite(candidateUnrealized) ||
            !std::isfinite(candidateEquity) ||
            !std::isfinite(candidateInitialMargin) ||
            !std::isfinite(candidateMaintenanceMargin) ||
            !std::isfinite(candidateAvailable) ||
            !std::isfinite(adverseMove) ||
            !std::isfinite(candidateClosePrice) ||
            !std::isfinite(candidateCloseFee) ||
            !std::isfinite(candidateSlippageCost) ||
            !std::isfinite(candidateLiquidationEquity) ||
            (candidateEquity > 0.0 && !std::isfinite(candidateExposureRatio)))
            return LedgerResult::InvalidInput;

        appliedFillIds_.insert(fill.fillId);
        state_.walletBalance = newWallet;
        state_.realizedTradingPnL += realizedDelta;
        state_.totalTradingFees += fill.feeAmount;
        state_.averageEntryPrice = newAverageEntryPrice;
        state_.signedPositionQty = normalizedNewQty;
        // Execution price and mark price are distinct market/accounting inputs.
        // Keep the latest mark; use the first fill only to initialize an unset mark.
        if (state_.markPrice <= 0.0) state_.markPrice = fill.price;
        lastLedgerEventTimestamp_ = std::max(lastLedgerEventTimestamp_, fill.timestamp);
        recalculate();
        return LedgerResult::Applied;
    }

    LedgerResult applyFunding(const LedgerFundingEvent& event)
    {
        if (!valid_ || event.eventId.empty() ||
            !std::isfinite(event.rate) || event.timestamp <= 0)
            return LedgerResult::InvalidInput;
        if (appliedFundingIds_.count(event.eventId) != 0 ||
            appliedFundingTimestamps_.count(event.timestamp) != 0)
            return LedgerResult::Duplicate;
        if (event.timestamp < lastLedgerEventTimestamp_)
            return LedgerResult::InvalidInput;

        const double cashFlow =
            -state_.signedPositionQty * state_.markPrice * event.rate;
        const double candidateWallet = state_.walletBalance + cashFlow;
        const double candidateFunding = state_.cumulativeFunding + cashFlow;
        const double candidateEquity = candidateWallet + state_.unrealizedPnL;
        const double candidateAvailable =
            candidateEquity - state_.initialMargin;
        const double adverseMove =
            state_.markPrice * (config_.closeSlippageBps / 10000.0);
        const double closePrice = state_.signedPositionQty > 0.0
            ? state_.markPrice - adverseMove : state_.markPrice + adverseMove;
        const double closeFee =
            std::abs(state_.signedPositionQty * closePrice) *
            config_.closeTakerFeeRate;
        const double slippageCost =
            std::abs(state_.signedPositionQty) * adverseMove;
        const double candidateLiquidationEquity =
            candidateEquity - closeFee - slippageCost;
        const double candidateExposureRatio = candidateEquity > 0.0
            ? state_.grossNotional / candidateEquity
            : (state_.grossNotional > 0.0 ? INFINITY : 0.0);
        if (!std::isfinite(cashFlow) || !std::isfinite(candidateWallet) ||
            !std::isfinite(candidateFunding) || !std::isfinite(candidateEquity) ||
            !std::isfinite(candidateAvailable) || !std::isfinite(adverseMove) ||
            !std::isfinite(closePrice) || !std::isfinite(closeFee) ||
            !std::isfinite(slippageCost) ||
            !std::isfinite(candidateLiquidationEquity) ||
            (candidateEquity > 0.0 && !std::isfinite(candidateExposureRatio)))
            return LedgerResult::InvalidInput;

        appliedFundingIds_.insert(event.eventId);
        appliedFundingTimestamps_.insert(event.timestamp);
        state_.walletBalance += cashFlow;
        state_.cumulativeFunding += cashFlow;
        lastLedgerEventTimestamp_ = std::max(lastLedgerEventTimestamp_, event.timestamp);
        recalculate();
        return LedgerResult::Applied;
    }

    // Simulate a forced-close fill in the research ledger. This does not
    // submit an exchange order or reproduce an exchange liquidation engine.
    LedgerResult executeLiquidation(const std::string& eventId,
                                    std::int64_t timestamp)
    {
        if (!valid_ || eventId.empty() || timestamp <= 0)
            return LedgerResult::InvalidInput;
        if (appliedLiquidationIds_.count(eventId) != 0)
            return LedgerResult::Duplicate;
        if (timestamp < lastLedgerEventTimestamp_)
            return LedgerResult::InvalidInput;
        if (riskMode_ != RiskMode::Liquidating ||
            state_.signedPositionQty == 0.0 || state_.markPrice <= 0.0)
            return LedgerResult::InvalidInput;

        const double qty = state_.signedPositionQty;
        const double adverseFraction = config_.closeSlippageBps / 10000.0;
        const double fillPrice = qty > 0.0
            ? state_.markPrice * (1.0 - adverseFraction)
            : state_.markPrice * (1.0 + adverseFraction);
        const double fee = std::abs(qty * fillPrice) *
                           config_.closeTakerFeeRate;
        if (!std::isfinite(fillPrice) || fillPrice <= 0.0 ||
            !std::isfinite(fee) || fee < 0.0)
            return LedgerResult::InvalidInput;

        ResearchFill liquidationFill;
        liquidationFill.fillId = "LIQ-FILL:" + eventId;
        liquidationFill.orderId = "LIQ-ORDER:" + eventId;
        liquidationFill.symbol = config_.symbol;
        liquidationFill.timestamp = timestamp;
        liquidationFill.quantity = std::abs(qty);
        liquidationFill.price = fillPrice;
        liquidationFill.feeAmount = fee;
        liquidationFill.isBuy = qty < 0.0; // Buy to close shorts; sell to close longs.

        const LedgerResult result = applyFill(liquidationFill);
        if (result == LedgerResult::Applied) {
            appliedLiquidationIds_.insert(eventId);
            lastLedgerEventTimestamp_ = std::max(lastLedgerEventTimestamp_, timestamp);
        }
        return result;
    }

    bool markToMarket(double markPrice)
    {
        if (!valid_ || !std::isfinite(markPrice) || markPrice <= 0.0) return false;

        // Validate every derived accounting value before mutating the snapshot.
        // Extreme but finite prices can still overflow when multiplied by quantity.
        const double qty = state_.signedPositionQty;
        const double grossNotional = std::abs(qty * markPrice);
        const double unrealizedPnL = qty == 0.0 ? 0.0 :
            qty * (markPrice - state_.averageEntryPrice);
        const double equity = state_.walletBalance + unrealizedPnL;
        const double initialMargin = grossNotional / config_.maxLeverage;
        const double maintenanceMargin =
            grossNotional * config_.maintenanceMarginRate;
        const double availableBalance = equity - initialMargin;
        const double adverseMove =
            markPrice * (config_.closeSlippageBps / 10000.0);
        const double closePrice = qty > 0.0
            ? markPrice - adverseMove : markPrice + adverseMove;
        const double closeFee =
            std::abs(qty * closePrice) * config_.closeTakerFeeRate;
        const double slippageCost = std::abs(qty) * adverseMove;
        const double liquidationEquity = equity - closeFee - slippageCost;
        const double grossExposureRatio = equity > 0.0
            ? grossNotional / equity
            : (grossNotional > 0.0 ? INFINITY : 0.0);

        if ((equity > 0.0 && !std::isfinite(grossExposureRatio)) ||
            !std::isfinite(grossNotional) || !std::isfinite(unrealizedPnL) ||
            !std::isfinite(equity) || !std::isfinite(initialMargin) ||
            !std::isfinite(maintenanceMargin) || !std::isfinite(availableBalance) ||
            !std::isfinite(adverseMove) || !std::isfinite(closePrice) ||
            !std::isfinite(closeFee) || !std::isfinite(slippageCost) ||
            !std::isfinite(liquidationEquity))
            return false;

        state_.markPrice = markPrice;
        recalculate();
        return true;
    }

    const ResearchAccountSnapshot& snapshot() const { return state_; }

private:
    static bool validConfig(const ResearchLedgerConfig& c)
    {
        return !c.symbol.empty() &&
            std::isfinite(c.maxLeverage) && c.maxLeverage > 0.0 && c.maxLeverage <= 1.0 &&
            std::isfinite(c.maintenanceMarginRate) &&
            c.maintenanceMarginRate >= 0.0 && c.maintenanceMarginRate < 1.0 &&
            std::isfinite(c.closeTakerFeeRate) && c.closeTakerFeeRate >= 0.0 &&
            std::isfinite(c.closeSlippageBps) &&
            c.closeSlippageBps >= 0.0 && c.closeSlippageBps < 10000.0 &&
            std::isfinite(c.maxRiskFraction) &&
            c.maxRiskFraction > 0.0 && c.maxRiskFraction <= 0.01;
    }

    void recalculate()
    {
        const double qty = state_.signedPositionQty;
        const double mark = state_.markPrice;
        state_.grossNotional = std::abs(qty * mark);
        state_.unrealizedPnL = qty == 0.0 ? 0.0 :
            qty * (mark - state_.averageEntryPrice);
        state_.equity = state_.walletBalance + state_.unrealizedPnL;
        state_.initialMargin = state_.grossNotional / config_.maxLeverage;
        state_.maintenanceMargin =
            state_.grossNotional * config_.maintenanceMarginRate;
        state_.availableBalance = state_.equity - state_.initialMargin;
        state_.grossExposureRatio = state_.equity > 0.0
            ? state_.grossNotional / state_.equity
            : (state_.grossNotional > 0.0 ? INFINITY : 0.0);

        // Escalate monotonically: ReduceOnly can still deteriorate into
        // Liquidating. Recovery requires an explicit, health-checked reset.
        if (riskMode_ == RiskMode::Active || riskMode_ == RiskMode::ReduceOnly) {
            if (state_.equity <= state_.maintenanceMargin) {
                riskMode_ = RiskMode::Liquidating;
            } else if (riskMode_ == RiskMode::Active &&
                       state_.availableBalance < 0.0) {
                riskMode_ = RiskMode::ReduceOnly;
            }
        }

        if (qty == 0.0 || mark <= 0.0) {
            state_.liquidationEquity = state_.equity;
            return;
        }
        const double adverseMove = mark * (config_.closeSlippageBps / 10000.0);
        const double closePrice = qty > 0.0 ? mark - adverseMove : mark + adverseMove;
        const double closeFee =
            std::abs(qty * closePrice) * config_.closeTakerFeeRate;
        const double slippageCost = std::abs(qty) * adverseMove;
        state_.liquidationEquity =
            state_.equity - closeFee - slippageCost;
    }

    ResearchLedgerConfig config_;
    ResearchAccountSnapshot state_;
    std::unordered_set<std::string> appliedFillIds_;
    std::unordered_set<std::string> appliedFundingIds_;
    std::unordered_set<std::int64_t> appliedFundingTimestamps_;
    std::unordered_set<std::string> appliedLiquidationIds_;
    std::int64_t lastLedgerEventTimestamp_ = 0;
    bool valid_ = false;
    RiskMode riskMode_ = RiskMode::Active;
};

} // namespace research
