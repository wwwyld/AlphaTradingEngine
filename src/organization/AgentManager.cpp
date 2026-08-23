#include "organization/AgentManager.h"

namespace organization {

bool AgentManager::registerAgent(const Agent& agent)
{
    if (agent.id.empty()) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    return agents_.emplace(agent.id, agent).second;
}

bool AgentManager::removeAgent(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return agents_.erase(id) > 0;
}

bool AgentManager::setAvailability(const std::string& id, bool available)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = agents_.find(id);
    if (it == agents_.end()) return false;
    it->second.available = available;
    return true;
}

Agent* AgentManager::find(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = agents_.find(id);
    return it == agents_.end() ? nullptr : &it->second;
}

const Agent* AgentManager::find(const std::string& id) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = agents_.find(id);
    return it == agents_.end() ? nullptr : &it->second;
}

std::vector<Agent> AgentManager::snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Agent> result;
    result.reserve(agents_.size());
    for (const auto& [id, agent] : agents_) result.push_back(agent);
    return result;
}

} // namespace organization
