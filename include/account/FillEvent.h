#pragma once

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

}
