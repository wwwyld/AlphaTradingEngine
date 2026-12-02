#include "strategies/TrendStrategyAdapter.h"
#include <string>

namespace strategies {
std::vector<Signal> TrendStrategyAdapter::generate(
    const market::KlineSeries& m15,
    const market::KlineSeries& h1,
    const market::KlineSeries& h4,
    research::TrendPullbackBreakoutConfig config) {
    research::TrendPullbackBreakoutStrategy strategy(config);
    const auto raw = strategy.generate(m15, h1, h4);
    std::vector<Signal> result(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        auto& signal = result[i];
        signal.symbol = m15.symbol;
        if (!raw[i].valid) continue;
        signal.action = raw[i].side == research::TradeSide::Long
            ? SignalAction::BUY : SignalAction::SELL;
        signal.confidence = 1.0;
        // Quantity is deliberately unset: RiskManager must calculate it from
        // current mark price, stop distance, fees, slippage, and account limits.
        signal.qty = 0.0;
        signal.entryPrice = m15.candles[i].close;
        signal.stopPrice = raw[i].stopLoss;
        signal.takeProfit = raw[i].takeProfit;
        signal.reason = "trend_pullback_breakout|bar_close_ms=" +
                        std::to_string(m15.candles[i].closeTimeMs);
    }
    return result;
}
}
