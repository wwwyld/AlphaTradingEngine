#pragma once

#include <cmath>
#include <string>
#include <vector>

namespace research {

struct FactorObservation {
    std::string symbol;
    std::string timestamp;
    double value = 0.0;
    double forwardReturn = 0.0;
};

struct FactorResult {
    std::size_t observations = 0;
    double mean = 0.0;
    double stddev = 0.0;
    double correlation = 0.0;
    bool valid = false;
};

class FactorEngine {
public:
    FactorResult evaluate(const std::vector<FactorObservation>& observations) const
    {
        FactorResult result;
        result.observations = observations.size();
        if (observations.empty()) return result;

        double sumX = 0.0;
        double sumY = 0.0;
        for (const auto& observation : observations) {
            if (!std::isfinite(observation.value) || !std::isfinite(observation.forwardReturn)) return result;
            sumX += observation.value;
            sumY += observation.forwardReturn;
        }

        const double n = static_cast<double>(observations.size());
        result.mean = sumX / n;
        const double meanY = sumY / n;
        double varX = 0.0;
        double varY = 0.0;
        double covariance = 0.0;
        for (const auto& observation : observations) {
            const double dx = observation.value - result.mean;
            const double dy = observation.forwardReturn - meanY;
            varX += dx * dx;
            varY += dy * dy;
            covariance += dx * dy;
        }

        result.stddev = std::sqrt(varX / n);
        if (varX > 0.0 && varY > 0.0) {
            result.correlation = covariance / std::sqrt(varX * varY);
        }
        result.valid = true;
        return result;
    }
};

} // namespace research
