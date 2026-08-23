#pragma once

#include <string>
#include <unordered_map>

namespace research {

struct StrategyRuntimeStatus {
    bool running = false;
    double pnl = 0.0;
    double drawdown = 0.0;
};

class StrategyMonitor {
public:
    void update(const std::string& id, const StrategyRuntimeStatus& status)
    {
        states_[id] = status;
    }

    bool shouldDisable(const std::string& id, double maxDrawdown) const
    {
        auto it = states_.find(id);
        if (it == states_.end()) return false;
        return it->second.drawdown > maxDrawdown;
    }

private:
    std::unordered_map<std::string, StrategyRuntimeStatus> states_;
};

} // namespace research
