#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace research {

struct StrategyRecord {
    std::string id;
    std::string name;
    double score = 0.0;
    bool enabled = true;
};

class StrategyRegistry {
public:
    bool registerStrategy(StrategyRecord strategy)
    {
        if (strategy.id.empty()) return false;
        return strategies_.emplace(strategy.id, std::move(strategy)).second;
    }

    bool setEnabled(const std::string& id, bool enabled)
    {
        auto it = strategies_.find(id);
        if (it == strategies_.end()) return false;
        it->second.enabled = enabled;
        return true;
    }

    const StrategyRecord* find(const std::string& id) const
    {
        auto it = strategies_.find(id);
        return it == strategies_.end() ? nullptr : &it->second;
    }

    std::vector<StrategyRecord> enabledStrategies() const
    {
        std::vector<StrategyRecord> result;
        for (const auto& [id, strategy] : strategies_) {
            if (strategy.enabled) result.push_back(strategy);
        }
        return result;
    }

private:
    std::unordered_map<std::string, StrategyRecord> strategies_;
};

} // namespace research
