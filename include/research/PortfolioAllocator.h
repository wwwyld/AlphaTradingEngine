#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace research {

struct StrategyAllocation {
    std::string strategyId;
    double weight = 0.0;
};

class PortfolioAllocator {
public:
    std::vector<StrategyAllocation> allocate(const std::vector<StrategyAllocation>& candidates,
                                              double maxWeight = 1.0) const
    {
        if (candidates.empty() || !std::isfinite(maxWeight) || maxWeight <= 0.0) return {};
        const double cap = std::min(1.0, maxWeight);
        double positiveSum = 0.0;
        for (const auto& candidate : candidates) {
            if (candidate.weight > 0.0 && std::isfinite(candidate.weight)) positiveSum += candidate.weight;
        }
        if (positiveSum <= 0.0) return {};

        std::vector<StrategyAllocation> result;
        result.reserve(candidates.size());
        for (const auto& candidate : candidates) {
            if (candidate.strategyId.empty() || candidate.weight <= 0.0 || !std::isfinite(candidate.weight)) continue;
            result.push_back({candidate.strategyId, candidate.weight / positiveSum * cap});
        }
        return result;
    }
};

} // namespace research
