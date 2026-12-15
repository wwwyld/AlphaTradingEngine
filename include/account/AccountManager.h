#pragma once

#include "Account.h"
#include "FundingRate.h"
#include "FillEvent.h"
#include "PnLEngine.h"
#include "PositionManager.h"

#include <cmath>
#include <string>

namespace account {

class AccountManager
{
public:
    explicit AccountManager(double initialCash = 0.0)
    {
        account_.cash = initialCash;
        account_.equity = initialCash;
        account_.available = initialCash;
    }

    void onFill(const FillEvent& fill)
    {
        if (!std::isfinite(fill.quantity) || !std::isfinite(fill.price) ||
            fill.quantity <= 0.0 || fill.price <= 0.0 || fill.symbol.empty()) return;

        const double cashDelta = fill.isBuy
            ? -(fill.quantity * fill.price)
            : (fill.quantity * fill.price);
        if (!std::isfinite(fill.fee) || fill.fee < 0.0) return;
        account_.cash += cashDelta - fill.fee;
        pnlEngine_.onFill(fill, positionManager_);
        positionManager_.onFill(fill);
        markToMarket(fill.symbol, fill.price);
    }

    void markToMarket(const std::string& symbol, double price)
    {
        if (!std::isfinite(price) || price <= 0.0) return;
        const Position* position = positionManager_.get(symbol);
        if (position == nullptr) {
            account_.equity = account_.cash;
            account_.margin = 0.0;
            account_.available = account_.equity;
            return;
        }

        const double marketValue = position->quantity * price;
        account_.equity = account_.cash + marketValue;
        // This paper ledger uses 1x notional initial margin. For the configured
        // 1x account, the position's full marked notional is unavailable collateral.
        account_.margin = std::abs(marketValue);
        account_.available = account_.equity - account_.margin;
        pnlEngine_.markToMarket(positionManager_, symbol, price);
    }

    bool restoreState(const Account& restoredAccount,
                      const Position& restoredPosition,
                      double realizedPnL,
                      double unrealizedPnL,
                      double totalFees,
                      double totalFundingCashImpact = 0.0,
                      std::int64_t lastProcessedFundingTimeMs = 0)
    {
        const double accountValues[] = {restoredAccount.cash, restoredAccount.equity,
            restoredAccount.margin, restoredAccount.available, realizedPnL, unrealizedPnL, totalFees, totalFundingCashImpact};
        for (double value : accountValues) if (!std::isfinite(value)) return false;
        if (restoredAccount.cash < 0.0 || restoredAccount.equity < 0.0 ||
            restoredAccount.margin < 0.0 ||
            totalFees < 0.0 ||
            (!restoredPosition.symbol.empty() && restoredPosition.symbol != "BTCUSDT") ||
            !std::isfinite(restoredPosition.quantity) || !std::isfinite(restoredPosition.averagePrice) ||
            restoredPosition.averagePrice < 0.0 ||
            (std::abs(restoredPosition.quantity) > 1e-12 && restoredPosition.averagePrice <= 0.0))
            return false;

        if (!fundingGuard_.restore(lastProcessedFundingTimeMs, totalFundingCashImpact)) return false;
        account_ = restoredAccount;
        positionManager_.restore(restoredPosition);
        pnlEngine_.realizedPnL = realizedPnL;
        pnlEngine_.unrealizedPnL = unrealizedPnL;
        pnlEngine_.totalFees = totalFees;
        totalFundingCashImpact_ = totalFundingCashImpact;
        return true;
    }

    bool applyFundingCashDelta(double cashDelta)
    {
        if (!std::isfinite(cashDelta)) return false;
        const double nextCash = account_.cash + cashDelta;
        const double nextEquity = account_.equity + cashDelta;
        const double nextAvailable = account_.available + cashDelta;
        const double nextFundingImpact = totalFundingCashImpact_ + cashDelta;
        if (!std::isfinite(nextCash) || !std::isfinite(nextEquity) ||
            !std::isfinite(nextAvailable) || !std::isfinite(nextFundingImpact) ||
            nextCash < 0.0 || nextEquity < 0.0 || nextAvailable < 0.0) return false;
        account_.cash = nextCash;
        account_.equity = nextEquity;
        account_.available = nextAvailable;
        totalFundingCashImpact_ = nextFundingImpact;
        return true;
    }

    double totalFundingCashImpact() const { return totalFundingCashImpact_; }
    std::int64_t lastProcessedFundingTimeMs() const { return fundingGuard_.lastProcessedFundingTimeMs(); }

    FundingSettlementResult settleFunding(double signedPositionQty, double markPrice,
                                           double fundingRate, std::int64_t fundingTimeMs)
    {
        FundingSettlementResult rejected;
        rejected.fundingRate = fundingRate;
        rejected.fundingTimeMs = fundingTimeMs;
        if (!std::isfinite(signedPositionQty) || !std::isfinite(markPrice) ||
            !std::isfinite(fundingRate) || markPrice <= 0.0 || fundingTimeMs <= 0 ||
            std::abs(signedPositionQty) <= 1e-12) {
            rejected.reason = "invalid funding inputs or flat position";
            return rejected;
        }
        const double cashDelta = -signedPositionQty * markPrice * fundingRate;
        if (!std::isfinite(cashDelta) || !std::isfinite(account_.cash + cashDelta) ||
            !std::isfinite(account_.equity + cashDelta) ||
            !std::isfinite(account_.available + cashDelta) ||
            !std::isfinite(totalFundingCashImpact_ + cashDelta) ||
            account_.cash + cashDelta < 0.0 || account_.equity + cashDelta < 0.0 ||
            account_.available + cashDelta < 0.0) {
            rejected.reason = "funding cash booking would violate account balance";
            return rejected;
        }
        auto result = fundingGuard_.settle(signedPositionQty, markPrice, fundingRate, fundingTimeMs);
        if (!result.applied) return result;
        if (!applyFundingCashDelta(result.cashDelta)) {
            // Preflight above makes this unreachable absent concurrent mutation.
            rejected.reason = "funding cash booking failed after settlement validation";
            return rejected;
        }
        return result;
    }

    const Account& account() const { return account_; }
    const PositionManager& positions() const { return positionManager_; }
    const PnLEngine& pnl() const { return pnlEngine_; }

private:
    Account account_;
    PositionManager positionManager_;
    PnLEngine pnlEngine_;
    double totalFundingCashImpact_ = 0.0;
    FundingSettlementGuard fundingGuard_;
};

}
