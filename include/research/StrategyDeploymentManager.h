#pragma once

#include "RiskEvaluator.h"
#include "StrategyRegistry.h"

#include <string>

namespace research {

struct DeploymentRequest {
    std::string strategyId;
    StrategyScore score;
    RiskEvaluation risk;
};

struct DeploymentResult {
    bool deployed = false;
    std::string reason;
};

class StrategyDeploymentManager {
public:
    DeploymentResult deploy(const DeploymentRequest& request, StrategyRegistry& registry) const
    {
        if (request.strategyId.empty()) {
            return {false, "empty strategy id"};
        }
        if (!request.score.valid) {
            return {false, "invalid strategy score"};
        }
        if (!request.risk.acceptable) {
            return {false, "risk rejected"};
        }
        if (registry.find(request.strategyId) == nullptr) {
            return {false, "strategy not registered"};
        }
        registry.setEnabled(request.strategyId, true);
        return {true, "deployed"};
    }
};

} // namespace research
