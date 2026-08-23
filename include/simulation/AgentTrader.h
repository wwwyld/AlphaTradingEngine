#pragma once

#include "simulation/SimulationEngine.h"
#include <string>
#include <utility>

namespace simulation {

enum class AgentAction { HOLD, BUY, SELL };

struct AgentOrder {
    std::string agentId;
    std::string symbol;
    AgentAction action = AgentAction::HOLD;
    double quantity = 0.0;
};

class AgentTrader {
public:
    explicit AgentTrader(std::string id) : id_(std::move(id)) {}

    AgentOrder decide(const MarketTick& tick) const
    {
        AgentOrder order;
        order.agentId = id_;
        order.symbol = tick.symbol;
        return order;
    }

private:
    std::string id_;
};

} // namespace simulation
