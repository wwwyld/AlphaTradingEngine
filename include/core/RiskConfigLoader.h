#pragma once
#include "core/RiskManager.h"
#include <string>

class RiskConfigLoader {
public:
    static RiskConfig loadFromFile(const std::string& path, const RiskConfig& defaults = RiskConfig{});
};
