#pragma once

#include <string>

namespace research {

enum class StrategyState {
    RESEARCH,
    VALIDATED,
    APPROVED,
    DEPLOYED,
    DISABLED
};

struct StrategyLifecycle {
    std::string strategyId;
    StrategyState state = StrategyState::RESEARCH;
};

class StrategyLifecycleManager {
public:
    bool transition(StrategyLifecycle& strategy, StrategyState next) const
    {
        if (strategy.strategyId.empty()) return false;

        switch (strategy.state) {
        case StrategyState::RESEARCH:
            return set(strategy, next, StrategyState::VALIDATED);
        case StrategyState::VALIDATED:
            return set(strategy, next, StrategyState::APPROVED);
        case StrategyState::APPROVED:
            return set(strategy, next, StrategyState::DEPLOYED);
        case StrategyState::DEPLOYED:
            return set(strategy, next, StrategyState::DISABLED);
        case StrategyState::DISABLED:
            return false;
        }
        return false;
    }

private:
    bool set(StrategyLifecycle& strategy, StrategyState next, StrategyState allowed) const
    {
        if (next != allowed) return false;
        strategy.state = next;
        return true;
    }
};

} // namespace research
