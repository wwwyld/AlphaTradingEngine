#pragma once

#include <string>

namespace AlphaTrading {

struct Position {
    std::string symbol;
    double quantity{0.0};
    double averagePrice{0.0};
    double unrealizedPnL{0.0};
    double realizedPnL{0.0};
};

}
