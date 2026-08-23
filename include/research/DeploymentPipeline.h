#pragma once

#include "RiskEvaluator.h"
#include "StrategyEvaluator.h"

#include <string>

namespace research {

struct DeploymentDecision {
    std::string strategyId;
    bool approved = false;
    std::string reason;
};

class DeploymentPipeline {
public:
    DeploymentDecision evaluate(const std::string& strategyId,
                                const StrategyScore& score,
                                const RiskEvaluation& risk) const
    {
        DeploymentDecision decision;
        decision.strategyId = strategyId;

        if (strategyId.empty()) {
            decision.reason = "empty strategy id";
            return decision;
        }

        if (!score.valid) {
            decision.reason = "invalid strategy score";
            return decision;
        }

        if (!risk.acceptable) {
            decision.reason = "risk constraints rejected strategy";
            return decision;
        }

        decision.approved = true;
        decision.reason = "approved for deployment";
        return decision;
    }
};

} // namespace research
