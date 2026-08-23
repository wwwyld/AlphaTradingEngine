#pragma once

#include <string>
#include <cstdint>

namespace AlphaTrading {

struct Trade {
    std::string tradeId;
    std::string orderId;
    std::string symbol;
    double price{0.0};
    double quantity{0.0};
    double fee{0.0};
    uint64_t timestamp{0};
};

}
