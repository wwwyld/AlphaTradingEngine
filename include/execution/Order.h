#pragma once

#include <string>

namespace execution {

enum class OrderSide {
    BUY,
    SELL
};

enum class OrderType {
    MARKET,
    LIMIT
};

struct Order {
    std::string id;
    std::string symbol;
    OrderSide side = OrderSide::BUY;
    OrderType type = OrderType::MARKET;
    double quantity = 0.0;
    double price = 0.0;
};

}
