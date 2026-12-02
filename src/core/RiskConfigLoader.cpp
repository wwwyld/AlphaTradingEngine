#include "core/RiskConfigLoader.h"
#include <fstream>
#include <sstream>

namespace {
std::string trim(const std::string& s) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}
}

RiskConfig RiskConfigLoader::loadFromFile(const std::string& path, const RiskConfig& defaults) {
    RiskConfig cfg = defaults;

    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return cfg;
    }

    std::string line;
    while (std::getline(ifs, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        const auto pos = line.find('=');
        if (pos == std::string::npos) continue;

        const auto key = trim(line.substr(0, pos));
        const auto value = trim(line.substr(pos + 1));

        std::istringstream iss(value);
        if (key == "max_abs_position_qty") {
            iss >> cfg.maxAbsPositionQty;
        } else if (key == "max_order_notional") {
            iss >> cfg.maxOrderNotional;
        } else if (key == "max_orders_per_minute") {
            iss >> cfg.maxOrdersPerMinute;
        } else if (key == "max_consecutive_losses") {
            iss >> cfg.maxConsecutiveLosses;
        } else if (key == "max_daily_loss") {
            iss >> cfg.maxDailyLoss;
        } else if (key == "account_equity") {
            iss >> cfg.accountEquity;
        } else if (key == "max_leverage") {
            iss >> cfg.maxLeverage;
        } else if (key == "max_risk_per_trade") {
            iss >> cfg.maxRiskPerTrade;
        } else if (key == "taker_fee_rate") {
            iss >> cfg.takerFeeRate;
        } else if (key == "slippage_rate") {
            iss >> cfg.slippageRate;
        }
    }

    return cfg;
}

RiskConfig RiskConfigLoader::loadFromProfile(const std::string& profile,
                                           const RiskConfig& defaults,
                                           const std::string& configRoot) {
    const std::string profilePath = configRoot + "/" + profile + "/risk.conf";
    auto cfg = loadFromFile(profilePath, defaults);
    if (cfg.maxAbsPositionQty == defaults.maxAbsPositionQty &&
        cfg.maxOrderNotional == defaults.maxOrderNotional &&
        cfg.maxOrdersPerMinute == defaults.maxOrdersPerMinute &&
        cfg.maxConsecutiveLosses == defaults.maxConsecutiveLosses &&
        cfg.maxDailyLoss == defaults.maxDailyLoss &&
        cfg.accountEquity == defaults.accountEquity &&
        cfg.maxLeverage == defaults.maxLeverage &&
        cfg.maxRiskPerTrade == defaults.maxRiskPerTrade &&
        cfg.takerFeeRate == defaults.takerFeeRate &&
        cfg.slippageRate == defaults.slippageRate) {
        return loadFromFile(configRoot + "/risk.conf", defaults);
    }
    return cfg;
}
