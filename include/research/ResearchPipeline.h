#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace research {

struct FactorObservation {
    std::string symbol;
    std::string factor;
    double value = 0.0;
    std::string timestamp;
};

struct Experiment {
    std::string id;
    std::string hypothesis;
    std::vector<FactorObservation> observations;
};

struct ExperimentResult {
    std::string experimentId;
    std::size_t observations = 0;
    double averageReturn = 0.0;
    double winRate = 0.0;
    double maxDrawdown = 0.0;
    bool valid = false;
};

class ResearchPipeline {
public:
    ExperimentResult evaluate(const Experiment& experiment) const
    {
        ExperimentResult result;
        result.experimentId = experiment.id;
        result.observations = experiment.observations.size();
        if (experiment.observations.empty()) return result;

        double sum = 0.0;
        std::size_t wins = 0;
        double peak = 0.0;
        double equity = 0.0;
        double maxDrawdown = 0.0;

        for (const auto& observation : experiment.observations) {
            sum += observation.value;
            if (observation.value > 0.0) ++wins;
            equity += observation.value;
            peak = std::max(peak, equity);
            if (peak > 0.0) {
                maxDrawdown = std::max(maxDrawdown, (peak - equity) / peak);
            }
        }

        result.averageReturn = sum / static_cast<double>(result.observations);
        result.winRate = static_cast<double>(wins) / static_cast<double>(result.observations);
        result.maxDrawdown = maxDrawdown;
        result.valid = true;
        return result;
    }
};

} // namespace research
