#pragma once
#include "core/RiskManager.h"
#include <string>

class RiskConfigLoader {
public:
    static RiskConfig loadFromFile(const std::string& path, const RiskConfig& defaults = RiskConfig{});
    static RiskConfig loadFromProfile(const std::string& profile,
                                      const RiskConfig& defaults = RiskConfig{},
                                      const std::string& configRoot = "config");
};
