#pragma once

#include <string>
#include <cstdint>

namespace AlphaTrading {

enum class OrderSide {
    BUY,
    SELL
};

enum class OrderStatus {
    NEW,
    SUBMITTED,
    PARTIALLY_FILLED,
    FILLED,
    CANCELED,
    REJECTED
};

struct Order {
    std::string id;
    std::string symbol;
    OrderSide side{OrderSide::BUY};
    double price{0.0};
    double quantity{0.0};
    double filledQuantity{0.0};
    OrderStatus status{OrderStatus::NEW};
    uint64_t timestamp{0};
};

}
