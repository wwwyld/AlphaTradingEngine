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
    position.quantity += trade.quantity;
}

const std::unordered_map<std::string, Position>& Account::positions() const {
    return positions_;
}

}
