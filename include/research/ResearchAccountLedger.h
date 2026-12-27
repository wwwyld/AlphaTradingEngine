#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>

namespace research {

enum class LedgerResult { Applied, Duplicate, InvalidInput, UnsupportedSymbol };

struct ResearchLedgerConfig {
    std::string symbol = "BTCUSDT";
    double maxLeverage = 1.0;
    double maintenanceMarginRate = 0.005;
    double closeTakerFeeRate = 0.0005;
    double closeSlippageBps = 2.0;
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

struct FundingEvent {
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

    LedgerResult applyFill(const ResearchFill& fill)
    {
        if (!valid_ || fill.fillId.empty() || fill.orderId.empty() ||
            fill.symbol.empty() || fill.timestamp <= 0 || !std::isfinite(fill.quantity) ||
            !std::isfinite(fill.price) || !std::isfinite(fill.feeAmount) ||
            fill.quantity <= 0.0 || fill.price <= 0.0 || fill.feeAmount < 0.0)
            return LedgerResult::InvalidInput;
        if (fill.symbol != config_.symbol) return LedgerResult::UnsupportedSymbol;
        if (appliedFillIds_.count(fill.fillId) != 0) return LedgerResult::Duplicate;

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
            !std::isfinite(newWallet)) return LedgerResult::InvalidInput;

        appliedFillIds_.insert(fill.fillId);
        state_.walletBalance = newWallet;
        state_.realizedTradingPnL += realizedDelta;
        state_.totalTradingFees += fill.feeAmount;

        if (oldQty == 0.0 ||
            (oldQty > 0.0 && signedFillQty > 0.0) ||
            (oldQty < 0.0 && signedFillQty < 0.0)) {
            state_.averageEntryPrice = std::abs(newQty) <= 1e-12 ? 0.0 :
                (std::abs(oldQty) * state_.averageEntryPrice +
                 fill.quantity * fill.price) / std::abs(newQty);
        } else if (std::abs(newQty) <= 1e-12) {
            state_.averageEntryPrice = 0.0;
        } else if ((oldQty > 0.0 && newQty < 0.0) ||
                   (oldQty < 0.0 && newQty > 0.0)) {
            state_.averageEntryPrice = fill.price;
        }

        state_.signedPositionQty = std::abs(newQty) <= 1e-12 ? 0.0 : newQty;
        state_.markPrice = fill.price;
        recalculate();
        return LedgerResult::Applied;
    }

    LedgerResult applyFunding(const FundingEvent& event)
    {
        if (!valid_ || event.eventId.empty() ||
            !std::isfinite(event.rate) || event.timestamp <= 0)
            return LedgerResult::InvalidInput;
        if (appliedFundingIds_.count(event.eventId) != 0 ||
            appliedFundingTimestamps_.count(event.timestamp) != 0)
            return LedgerResult::Duplicate;

        const double cashFlow =
            -state_.signedPositionQty * state_.markPrice * event.rate;
        if (!std::isfinite(cashFlow) ||
            !std::isfinite(state_.walletBalance + cashFlow))
            return LedgerResult::InvalidInput;

        appliedFundingIds_.insert(event.eventId);
        appliedFundingTimestamps_.insert(event.timestamp);
        state_.walletBalance += cashFlow;
        state_.cumulativeFunding += cashFlow;
        recalculate();
        return LedgerResult::Applied;
    }

    bool markToMarket(double markPrice)
    {
        if (!valid_ || !std::isfinite(markPrice) || markPrice <= 0.0) return false;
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
            c.closeSlippageBps >= 0.0 && c.closeSlippageBps < 10000.0;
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

        if (qty == 0.0 || mark <= 0.0) {
            state_.liquidationEquity = state_.equity;
            return;
        }
        const double adverseMove = mark * config_.closeSlippageBps / 10000.0;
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
    bool valid_ = false;
};

} // namespace research
