#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace research {

struct BacktestPoint {
    std::string timestamp;
    double returnValue = 0.0;
};

struct BacktestResult {
    std::size_t observations = 0;
    double totalReturn = 0.0;
    double averageReturn = 0.0;
    double volatility = 0.0;
    double winRate = 0.0;
    double maxDrawdown = 0.0;
    bool valid = false;
};

class BacktestEngine {
public:
    BacktestResult run(const std::vector<BacktestPoint>& points) const
    {
        BacktestResult result;
        result.observations = points.size();
        if (points.empty()) return result;

        double equity = 1.0;
        double peak = 1.0;
        double sum = 0.0;
        double sumSquares = 0.0;
        std::size_t wins = 0;

        for (const auto& point : points) {
            if (!std::isfinite(point.returnValue) || point.returnValue <= -1.0) {
                return result;
            }
            sum += point.returnValue;
            sumSquares += point.returnValue * point.returnValue;
            if (point.returnValue > 0.0) ++wins;
            equity *= (1.0 + point.returnValue);
            peak = std::max(peak, equity);
            if (peak > std::numeric_limits<double>::epsilon()) {
                result.maxDrawdown = std::max(result.maxDrawdown, (peak - equity) / peak);
            }
        }

        const double n = static_cast<double>(points.size());
        result.totalReturn = equity - 1.0;
        result.averageReturn = sum / n;
        const double variance = std::max(0.0, sumSquares / n - result.averageReturn * result.averageReturn);
        result.volatility = std::sqrt(variance);
        result.winRate = static_cast<double>(wins) / n;
        result.valid = true;
        return result;
    }
};

} // namespace research
