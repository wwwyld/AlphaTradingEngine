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
    double fee = 0.0;
};

inline FillEvent toFillEvent(const ::Event& event)
{
    FillEvent fill;
    fill.symbol = event.symbol;
    fill.quantity = event.qty;
    fill.price = event.price;
    fill.fee = event.fee;
    // Execution emits actions such as "BUY|id=123"; inspect the side token,
    // not the entire decorated event string.
    fill.isBuy = event.action == "BUY" || event.action == "buy" ||
                 event.action.rfind("BUY|", 0) == 0 || event.action.rfind("buy|", 0) == 0;
    return fill;
}

}
