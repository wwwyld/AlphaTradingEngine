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
                      double totalFundingCashImpact = 0.0)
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

        account_ = restoredAccount;
        positionManager_.restore(restoredPosition);
        pnlEngine_.realizedPnL = realizedPnL;
        pnlEngine_.unrealizedPnL = unrealizedPnL;
        pnlEngine_.totalFees = totalFees;
        totalFundingCashImpact_ = totalFundingCashImpact;
        return true;
    }

    const Account& account() const { return account_; }
    const PositionManager& positions() const { return positionManager_; }
    const PnLEngine& pnl() const { return pnlEngine_; }

private:
    Account account_;
    PositionManager positionManager_;
    PnLEngine pnlEngine_;
    double totalFundingCashImpact_ = 0.0;
};

}
