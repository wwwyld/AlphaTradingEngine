#pragma once
#include "Account.h"
#include "FillEvent.h"
#include "PnLEngine.h"
#include "PositionManager.h"
#include <cmath>
#include <stdexcept>
#include <string>
namespace account {
class AccountManager {
public:
    explicit AccountManager(double initialCash = 0.0) {
        if (!std::isfinite(initialCash) || initialCash < 0.0)
            throw std::invalid_argument("initial_cash_must_be_finite_and_nonnegative");
        account_.cash = initialCash;
        account_.equity = initialCash;
        account_.available = initialCash;
    }
    void onFill(const FillEvent& fill) {
        if (fill.symbol.empty() || !std::isfinite(fill.quantity) || !std::isfinite(fill.price) ||
            !std::isfinite(fill.fee) || fill.quantity <= 0.0 || fill.price <= 0.0 || fill.fee < 0.0)
            return;
        const double cashDelta = fill.isBuy ? -(fill.quantity * fill.price) : (fill.quantity * fill.price);
        account_.cash += cashDelta - fill.fee;
        pnlEngine_.onFill(fill, positionManager_);
        pnlEngine_.recordFee(fill.fee);
        positionManager_.onFill(fill);
        markToMarket(fill.symbol, fill.price);
    }
    void applyCashAdjustment(double adjustment) {\n        if (!std::isfinite(adjustment)) return;\n        account_.cash += adjustment;\n        account_.equity += adjustment;\n        account_.available = account_.equity - account_.margin;\n        pnlEngine_.recordFunding(adjustment);\n    }\n    void markToMarket(const std::string& symbol, double price) {
        const Position* position = positionManager_.get(symbol);
        if (position == nullptr) {
            account_.equity = account_.cash;
            account_.available = account_.equity - account_.margin;
            return;
        }
        const double marketValue = position->quantity * price;
        account_.equity = account_.cash + marketValue;
        account_.available = account_.equity - account_.margin;
        pnlEngine_.markToMarket(positionManager_, symbol, price);
    }
    const Account& account() const { return account_; }
    const PositionManager& positions() const { return positionManager_; }
    const PnLEngine& pnl() const { return pnlEngine_; }
private:
    Account account_;
    PositionManager positionManager_;
    PnLEngine pnlEngine_;
};
}
