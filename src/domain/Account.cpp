#include "domain/Account.h"

namespace alpha {

Account::Account(double initialBalance)
    : cash_(initialBalance) {}

double Account::balance() const {
    return cash_;
}

double Account::equity() const {
    return cash_;
}

void Account::updateTrade(const Trade& trade) {
    auto& position = positions_[trade.symbol];
    position.symbol = trade.symbol;

    const double totalValue =
        position.averagePrice * position.quantity +
        trade.price * trade.quantity;

    position.quantity += trade.quantity;

    if (position.quantity > 0) {
        position.averagePrice = totalValue / position.quantity;
    }
}

const std::unordered_map<std::string, Position>& Account::positions() const {
    return positions_;
}

}
