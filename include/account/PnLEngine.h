#pragma once

namespace account {

class PnLEngine {
public:
    double realizedPnL = 0.0;
    double unrealizedPnL = 0.0;

    double totalPnL() const {
        return realizedPnL + unrealizedPnL;
    }
};

}
