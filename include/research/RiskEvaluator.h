#pragma once

#include <algorithm>
#include <cmath>

namespace research {

struct RiskLimits {
    double maxDrawdown = 0.20;
    double maxVolatility = 0.10;
    double minWinRate = 0.45;
};

struct RiskEvaluation {
    bool acceptable = false;
    bool drawdownOk = false;
    bool volatilityOk = false;
    bool winRateOk = false;
};

class RiskEvaluator {
public:
    RiskEvaluation evaluate(double maxDrawdown, double volatility, double winRate,
                            const RiskLimits& limits = {}) const
    {
        RiskEvaluation result;
        if (!std::isfinite(maxDrawdown) || !std::isfinite(volatility) || !std::isfinite(winRate) ||
            limits.maxDrawdown < 0.0 || limits.maxVolatility < 0.0 || limits.minWinRate < 0.0 ||
            limits.minWinRate > 1.0) {
            return result;
        }
        result.drawdownOk = maxDrawdown <= limits.maxDrawdown;
        result.volatilityOk = volatility <= limits.maxVolatility;
        result.winRateOk = winRate >= limits.minWinRate;
        result.acceptable = result.drawdownOk && result.volatilityOk && result.winRateOk;
        return result;
    }
};

} // namespace research
