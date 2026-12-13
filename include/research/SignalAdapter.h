#pragma once

#include "core/PositionSizer.h"
#include "core/Signal.h"
#include "research/PortfolioBacktestEngine.h"

#include <optional>
#include <string>

namespace research {

inline std::optional<Signal> makeRiskManagedSignal(
    const std::string& symbol,
    const BacktestSignal& candidate,
    double entryPrice,
    double accountEquity,
    const risk::PositionSizingConfig& sizingConfig) {
    if (symbol.empty() || !candidate.valid ||
        (candidate.side != TradeSide::Long && candidate.side != TradeSide::Short) ||
        candidate.targetPrice <= 0.0) return std::nullopt;

    const bool isLong = candidate.side == TradeSide::Long;
    const auto sized = risk::calculatePositionSize(
        accountEquity, entryPrice, candidate.stopPrice, isLong, sizingConfig);
    if (!sized.approved) return std::nullopt;

    Signal signal;
    signal.symbol = symbol;
    signal.action = isLong ? SignalAction::BUY : SignalAction::SELL;
    signal.confidence = 1.0;
    signal.qty = sized.quantity;
    signal.reason = "trend_pullback_breakout|risk_sized";
    signal.stopPrice = candidate.stopPrice;
    signal.targetPrice = candidate.targetPrice;
    return signal;
}

} // namespace research
