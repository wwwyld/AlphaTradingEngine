#pragma once

#include "BacktestEngine.h"

#include <cmath>
#include <string>

namespace research {

struct StrategyScore {
    double totalReturn = 0.0;
    double volatility = 0.0;
    double maxDrawdown = 0.0;
    double winRate = 0.0;
    double score = 0.0;
    bool valid = false;
};

class StrategyEvaluator {
public:
    StrategyScore evaluate(const BacktestResult& result) const
    {
        StrategyScore score;
        if (!result.valid || result.observations == 0 || !std::isfinite(result.totalReturn) ||
            !std::isfinite(result.volatility) || !std::isfinite(result.maxDrawdown) ||
            !std::isfinite(result.winRate)) {
            return score;
        }

        score.totalReturn = result.totalReturn;
        score.volatility = result.volatility;
        score.maxDrawdown = result.maxDrawdown;
        score.winRate = result.winRate;

        // Simple risk-adjusted research score. This is a ranking metric, not a trading signal.
        score.score = result.totalReturn - result.volatility - result.maxDrawdown;
        score.valid = true;
        return score;
    }
};

} // namespace research
