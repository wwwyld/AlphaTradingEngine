#pragma once

#include <algorithm>
#include <cmath>

namespace risk {

enum class PositionSide { Long, Short };
enum class PositionProfitAction {
    Hold,
    TrailingActivated,
    TrailingUpdated,
    TrailingExit,
    InitialRiskExit,
    InvalidInput
};

struct PositionProfitConfig {
    // Research baseline only. These values are not claimed to be profitable.
    double activationR = 0.5;
    double trailingDistanceR = 0.5;
    double minimumLockedProfitR = 0.05;
};

struct PositionProfitInput {
    PositionSide side = PositionSide::Long;
    double quantity = 0.0;              // Absolute position quantity.
    double entryPrice = 0.0;
    double markPrice = 0.0;
    double initialStopPrice = 0.0;
    double initialRiskAmount = 0.0;     // Account-currency risk represented by 1R.
    double entryFeesPaid = 0.0;
    double estimatedExitFees = 0.0;
    double fundingCashImpact = 0.0;     // Positive means received; negative means paid.
    double estimatedExitSlippage = 0.0; // Cost estimate; do not double-count slippage in fill price.
};

struct PositionProfitResult {
    PositionProfitAction action = PositionProfitAction::InvalidInput;
    bool valid = false;
    bool trailingActive = false;
    double netUnrealizedPnl = 0.0;
    double activationThreshold = 0.0;
    double bestFavorablePrice = 0.0;
    double protectiveStopPrice = 0.0;
    const char* reason = "uninitialized";
};

struct PositionProfitCheckpoint {
    bool initialized = false;
    bool trailingActive = false;
    PositionSide side = PositionSide::Long;
    double bestFavorablePrice = 0.0;
    double protectiveStopPrice = 0.0;
};

class PositionProfitManager {
public:
    explicit PositionProfitManager(PositionProfitConfig config = {})
        : config_(config) {}

    bool validConfig() const {
        return std::isfinite(config_.activationR) && config_.activationR > 0.0 &&
               std::isfinite(config_.trailingDistanceR) && config_.trailingDistanceR > 0.0 &&
               std::isfinite(config_.minimumLockedProfitR) &&
               config_.minimumLockedProfitR >= 0.0 &&
               config_.minimumLockedProfitR < config_.activationR;
    }

    PositionProfitResult update(const PositionProfitInput& input) {
        PositionProfitResult out;
        if (!validConfig() || !validInput(input)) {
            out.reason = "invalid_config_or_position_input";
            return out;
        }

        const double direction = input.side == PositionSide::Long ? 1.0 : -1.0;
        const double grossPnl = direction * input.quantity *
                                (input.markPrice - input.entryPrice);
        const double costs = input.entryFeesPaid + input.estimatedExitFees +
                             input.estimatedExitSlippage - input.fundingCashImpact;
        const double netPnl = grossPnl - costs;
        const double activationThreshold = config_.activationR * input.initialRiskAmount;
        const double trailingDistance = config_.trailingDistanceR *
                                        input.initialRiskAmount / input.quantity;
        const double lockedProfitAmount = costs +
            config_.minimumLockedProfitR * input.initialRiskAmount;
        const double profitFloor = input.entryPrice +
            direction * lockedProfitAmount / input.quantity;

        if (!initialized_) {
            initialized_ = true;
            side_ = input.side;
            bestFavorablePrice_ = input.markPrice;
            protectiveStopPrice_ = input.initialStopPrice;
        } else if (side_ != input.side) {
            out.reason = "position_side_changed_without_reset";
            return out;
        }

        // The original risk stop remains active before and after trailing activation.
        const bool initialStopHit = input.side == PositionSide::Long
            ? input.markPrice <= input.initialStopPrice
            : input.markPrice >= input.initialStopPrice;
        if (initialStopHit) {
            return result(out, input, netPnl, activationThreshold,
                          PositionProfitAction::InitialRiskExit,
                          "initial_risk_stop_triggered");
        }

        if (!trailingActive_ && netPnl >= activationThreshold) {
            trailingActive_ = true;
            bestFavorablePrice_ = input.markPrice;
            protectiveStopPrice_ = calculateStop(input, trailingDistance, profitFloor);
            return result(out, input, netPnl, activationThreshold,
                          PositionProfitAction::TrailingActivated,
                          "net_profit_activation_reached");
        }

        if (!trailingActive_) {
            return result(out, input, netPnl, activationThreshold,
                          PositionProfitAction::Hold,
                          "waiting_for_net_profit_activation");
        }

        if (input.side == PositionSide::Long)
            bestFavorablePrice_ = std::max(bestFavorablePrice_, input.markPrice);
        else
            bestFavorablePrice_ = std::min(bestFavorablePrice_, input.markPrice);

        const double nextStop = calculateStop(input, trailingDistance, profitFloor);
        if (input.side == PositionSide::Long)
            protectiveStopPrice_ = std::max(protectiveStopPrice_, nextStop);
        else
            protectiveStopPrice_ = std::min(protectiveStopPrice_, nextStop);

        const bool trailingStopHit = input.side == PositionSide::Long
            ? input.markPrice <= protectiveStopPrice_
            : input.markPrice >= protectiveStopPrice_;
        return result(out, input, netPnl, activationThreshold,
                      trailingStopHit ? PositionProfitAction::TrailingExit
                                       : PositionProfitAction::TrailingUpdated,
                      trailingStopHit ? "trailing_profit_stop_triggered"
                                       : "trailing_stop_updated");
    }

    PositionProfitCheckpoint checkpoint() const {
        return {initialized_, trailingActive_, side_,
                bestFavorablePrice_, protectiveStopPrice_};
    }

    bool restore(const PositionProfitCheckpoint& state) {
        if (!state.initialized) {
            reset();
            return true;
        }
        if (!std::isfinite(state.bestFavorablePrice) ||
            !std::isfinite(state.protectiveStopPrice) ||
            state.bestFavorablePrice <= 0.0 ||
            state.protectiveStopPrice <= 0.0 ||
            (state.side != PositionSide::Long && state.side != PositionSide::Short))
            return false;
        initialized_ = state.initialized;
        trailingActive_ = state.trailingActive;
        side_ = state.side;
        bestFavorablePrice_ = state.bestFavorablePrice;
        protectiveStopPrice_ = state.protectiveStopPrice;
        return true;
    }

    void reset() {
        initialized_ = false;
        trailingActive_ = false;
        side_ = PositionSide::Long;
        bestFavorablePrice_ = 0.0;
        protectiveStopPrice_ = 0.0;
    }

private:
    static bool validInput(const PositionProfitInput& in) {
        const double values[] = {
            in.quantity, in.entryPrice, in.markPrice, in.initialStopPrice,
            in.initialRiskAmount, in.entryFeesPaid, in.estimatedExitFees,
            in.fundingCashImpact, in.estimatedExitSlippage
        };
        for (double value : values)
            if (!std::isfinite(value)) return false;
        if ((in.side != PositionSide::Long && in.side != PositionSide::Short) ||
            in.quantity <= 0.0 || in.entryPrice <= 0.0 || in.markPrice <= 0.0 ||
            in.initialRiskAmount <= 0.0 || in.entryFeesPaid < 0.0 ||
            in.estimatedExitFees < 0.0 || in.estimatedExitSlippage < 0.0)
            return false;
        if (in.side == PositionSide::Long)
            return in.initialStopPrice > 0.0 && in.initialStopPrice < in.entryPrice;
        return in.initialStopPrice > in.entryPrice;
    }

    double calculateStop(const PositionProfitInput& input,
                         double trailingDistance,
                         double profitFloor) const {
        if (input.side == PositionSide::Long) {
            return std::max({input.initialStopPrice,
                             bestFavorablePrice_ - trailingDistance,
                             profitFloor});
        }
        return std::min({input.initialStopPrice,
                         bestFavorablePrice_ + trailingDistance,
                         profitFloor});
    }

    PositionProfitResult result(PositionProfitResult out,
                                const PositionProfitInput& input,
                                double netPnl,
                                double activationThreshold,
                                PositionProfitAction action,
                                const char* reason) const {
        out.valid = true;
        out.action = action;
        out.trailingActive = trailingActive_;
        out.netUnrealizedPnl = netPnl;
        out.activationThreshold = activationThreshold;
        out.bestFavorablePrice = bestFavorablePrice_;
        out.protectiveStopPrice = protectiveStopPrice_;
        out.reason = reason;
        return out;
    }

    PositionProfitConfig config_;
    bool initialized_ = false;
    bool trailingActive_ = false;
    PositionSide side_ = PositionSide::Long;
    double bestFavorablePrice_ = 0.0;
    double protectiveStopPrice_ = 0.0;
};

} // namespace risk
