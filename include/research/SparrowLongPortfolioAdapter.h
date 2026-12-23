#pragma once

#include "research/SharedTrendGridPortfolioExecution.h"
#include "research/SparrowLongExecutionAdapter.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

struct SparrowLongPortfolioAdapterResult {
    bool valid = false;
    std::string error;
    std::vector<SharedPortfolioEntryOrder> orders;
    std::vector<SharedPortfolioStrategyExitEvent> exits;
    std::size_t entrySignals = 0;
    std::size_t exitSignals = 0;
};

// Converts Sparrow 5m events into shared-account 1m orders. The 2x ATR
// distance is a virtual sizing reference only: protectiveStopEnabled=false
// deliberately preserves Sparrow's EMA exit rather than inventing a stop.
inline SparrowLongPortfolioAdapterResult buildSparrowLongPortfolioEvents(
    const market::KlineSeries& fiveMinuteBars,
    const market::KlineSeries& minuteBars,
    const std::vector<SparrowLongExecutionEvent>& events,
    double initialEquity,
    double maxRiskFraction) {
    SparrowLongPortfolioAdapterResult out;
    const auto fail = [&](const char* message) {
        out.valid = false; out.error = message; return out;
    };
    if (!fiveMinuteBars.isValid() || fiveMinuteBars.interval != "5m" ||
        !minuteBars.isValid() || minuteBars.interval != "1m" ||
        fiveMinuteBars.symbol != minuteBars.symbol ||
        !std::isfinite(initialEquity) || initialEquity <= 0.0 ||
        !std::isfinite(maxRiskFraction) || maxRiskFraction <= 0.0 ||
        maxRiskFraction > 1.0)
        return fail("invalid_sparrow_portfolio_adapter_input");

    std::uint64_t nextOrderId = 0x8000000000000000ULL;
    std::size_t previousExecutionBar = 0;
    bool first = true;
    for (const auto& event : events) {
        if (event.signalBar5m >= fiveMinuteBars.candles.size() ||
            event.executionBar1m >= minuteBars.candles.size() ||
            minuteBars.candles[event.executionBar1m].openTimeMs <= event.signalCloseTimeMs ||
            (!first && event.executionBar1m < previousExecutionBar))
            return fail("invalid_or_unsorted_sparrow_execution_event");
        first = false;
        previousExecutionBar = event.executionBar1m;

        if (event.type == SparrowLongEventType::ExitLong) {
            out.exits.push_back({event.executionBar1m,
                SharedPortfolioSleeve::Trend, SharedPortfolioSide::Long,
                "sparrow_ema_exit"});
            ++out.exitSignals;
            continue;
        }

        if (event.type != SparrowLongEventType::EnterLong)
            return fail("unknown_sparrow_event_type");
        if (event.signalBar5m < 13)
            continue;

        double atrSum = 0.0;
        for (std::size_t i = event.signalBar5m - 13;
             i <= event.signalBar5m; ++i) {
            const auto& candle = fiveMinuteBars.candles[i];
            const double previousClose = i == 0
                ? candle.open : fiveMinuteBars.candles[i - 1].close;
            const double trueRange = std::max({
                candle.high - candle.low,
                std::abs(candle.high - previousClose),
                std::abs(candle.low - previousClose)});
            atrSum += trueRange;
        }
        const double atr = atrSum / 14.0;
        const double executionOpen = minuteBars.candles[event.executionBar1m].open;
        const double reference = std::min(event.signalClose, executionOpen);
        const double virtualStop = reference - 2.0 * atr;
        const double riskDistance = executionOpen - virtualStop;
        if (!std::isfinite(riskDistance) || riskDistance <= 0.0 ||
            !std::isfinite(virtualStop) || virtualStop <= 0.0)
            return fail("invalid_sparrow_virtual_risk_distance");

        SharedPortfolioEntryOrder order;
        order.orderId = nextOrderId++;
        order.activationBar = event.executionBar1m;
        order.sleeve = SharedPortfolioSleeve::Trend;
        order.side = SharedPortfolioSide::Long;
        order.kind = SharedPortfolioOrderKind::MarketAtOpen;
        order.requestedQuantity = initialEquity * maxRiskFraction / riskDistance;
        order.stopPrice = virtualStop;
        order.targetPrice = 0.0;
        order.protectiveStopEnabled = false;
        order.closeOnRegimeChange = false;
        out.orders.push_back(order);
        ++out.entrySignals;
    }
    out.valid = true;
    return out;
}

} // namespace research
