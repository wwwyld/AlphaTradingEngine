#pragma once

#include <string>
#include <utility>

namespace organization {

enum class AgentRole { CEO, RESEARCHER, DEVELOPER, RISK, ANALYST, TRADER };

struct Agent {
    std::string id;
    std::string name;
    AgentRole role = AgentRole::ANALYST;
    bool available = true;

    Agent() = default;
    Agent(std::string agentId, std::string agentName, AgentRole agentRole)
        : id(std::move(agentId)), name(std::move(agentName)), role(agentRole) {}
};

} // namespace organization
