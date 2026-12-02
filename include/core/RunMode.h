#pragma once
#include <optional>
#include <string>

enum class RunMode {
    PAPER,
    SHADOW,
    LIVE_READONLY,
    LIVE_TRADE
};

// Fail closed: the current Engine still uses synthetic market data.
// Enable only after a verified live feed and end-to-end safety tests exist.
inline constexpr bool liveTradingSupported() { return false; }

inline std::string runModeToString(RunMode mode) {
    switch (mode) {
        case RunMode::PAPER: return "paper";
        case RunMode::SHADOW: return "shadow";
        case RunMode::LIVE_READONLY: return "live_readonly";
        case RunMode::LIVE_TRADE: return "live_trade";
    }
    return "paper";
}

inline std::optional<RunMode> tryParseRunMode(const std::string& mode) {
    if (mode == "paper") return RunMode::PAPER;
    if (mode == "shadow") return RunMode::SHADOW;
    if (mode == "live_readonly") return RunMode::LIVE_READONLY;
    if (mode == "live_trade") return RunMode::LIVE_TRADE;
    return std::nullopt;
}

inline RunMode runModeFromString(const std::string& mode) {
    return tryParseRunMode(mode).value_or(RunMode::PAPER);
}
