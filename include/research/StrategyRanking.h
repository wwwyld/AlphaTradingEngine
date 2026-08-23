#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace research {

struct RankedStrategy {
    std::string strategyId;
    double score = 0.0;
    int rank = 0;
};

class StrategyRanking {
public:
    std::vector<RankedStrategy> rank(std::vector<RankedStrategy> strategies) const
    {
        std::sort(strategies.begin(), strategies.end(),
                  [](const auto& a, const auto& b) { return a.score > b.score; });

        int currentRank = 1;
        for (auto& strategy : strategies) {
            strategy.rank = currentRank++;
        }
        return strategies;
    }
};

} // namespace research
