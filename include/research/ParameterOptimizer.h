#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

namespace research {

struct ParameterCandidate {
    int id = 0;
    double score = -std::numeric_limits<double>::infinity();
};

struct OptimizationResult {
    ParameterCandidate best;
    std::size_t evaluated = 0;
    bool valid = false;
};

class ParameterOptimizer {
public:
    OptimizationResult selectBest(const std::vector<ParameterCandidate>& candidates) const
    {
        OptimizationResult result;
        result.evaluated = candidates.size();
        if (candidates.empty()) return result;

        for (const auto& candidate : candidates) {
            if (candidate.score > result.best.score) {
                result.best = candidate;
            }
        }

        result.valid = result.best.score != -std::numeric_limits<double>::infinity();
        return result;
    }
};

} // namespace research
