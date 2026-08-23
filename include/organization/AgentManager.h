#pragma once

#include "organization/Agent.h"
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace organization {

class AgentManager {
public:
    bool registerAgent(const Agent& agent);
    bool removeAgent(const std::string& id);
    bool setAvailability(const std::string& id, bool available);
    Agent* find(const std::string& id);
    const Agent* find(const std::string& id) const;
    std::vector<Agent> snapshot() const;

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, Agent> agents_;
};

} // namespace organization
