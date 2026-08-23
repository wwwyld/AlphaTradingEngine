#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace simulation {

struct MarketTick {
    std::string symbol;
    double price = 0.0;
    double volume = 0.0;
    std::string timestamp;
};

struct SimulationConfig {
    std::size_t maxTicks = 0;
};

class MarketSimulator {
public:
    explicit MarketSimulator(SimulationConfig config = {}) : config_(config) {}

    std::vector<MarketTick> select(const std::vector<MarketTick>& input) const
    {
        if (config_.maxTicks == 0 || input.size() <= config_.maxTicks) return input;
        return {input.begin(), input.begin() + static_cast<std::ptrdiff_t>(config_.maxTicks)};
    }

private:
    SimulationConfig config_;
};

class SimulationEngine {
public:
    using TickHandler = std::function<void(const MarketTick&)>;

    explicit SimulationEngine(SimulationConfig config = {}) : market_(config) {}

    std::size_t run(const std::vector<MarketTick>& ticks, const TickHandler& handler) const
    {
        const auto selected = market_.select(ticks);
        for (const auto& tick : selected) {
            if (handler) handler(tick);
        }
        return selected.size();
    }

private:
    MarketSimulator market_;
};

} // namespace simulation
