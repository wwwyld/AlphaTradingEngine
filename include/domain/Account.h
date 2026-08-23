#pragma once

#include <string>
#include <unordered_map>
#include "Position.h"
#include "Trade.h"

namespace alpha {

class Account {
public:
    explicit Account(double initialBalance = 0.0);

    double balance() const;
    double equity() const;

    void updateTrade(const Trade& trade);

    const std::unordered_map<std::string, Position>& positions() const;

private:
    double cash_;
    std::unordered_map<std::string, Position> positions_;
};

}
