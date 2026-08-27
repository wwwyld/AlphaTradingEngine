#pragma once

#include "../core/Event.h"

#include <cstdint>
#include <string>

namespace account {

struct FillEvent
{
    std::string orderId;
    std::string symbol;
    double quantity = 0.0;
    double price = 0.0;
    bool isBuy = true;
    std::int64_t timestamp = 0;
};

inline FillEvent toFillEvent(const ::Event& event)
{
    FillEvent fill;
    fill.symbol = event.symbol;
    fill.quantity = event.qty;
    fill.price = event.price;
    fill.isBuy = event.action == "BUY" || event.action == "buy";
    return fill;
}

}
