#pragma once

#include "research/SharedTrendGridPortfolioExecution.h"
#include "research/SparrowLongExecutionAdapter.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

struct Strategy001LongPortfolioConfig {
    double stoplossFraction = 0.10;
    double roi0 = 0.05;
    double roi20 = 0.04;
    double roi30 = 0.03;
    double roi60 = 0.01;
};

struct Strategy001LongPortfolioAdapterResult {
    bool valid = false;
    std::string error;
    std::vector<SharedPortfolioEntryOrder> orders;
    std::vector<SharedPortfolioStrategyExitEvent> exits;
    std::size_t entrySignals = 0;
    std::size_t exitSignals = 0;
};

// Perpetual-market execution adaptation of official Strategy001.
// The official strategy's 10% stoploss and time-tiered ROI are preserved.
// Position sizing is then constrained by the shared portfolio's risk budget.
// Entry/exit market fills use the next executable 1m open; this is not a
// reproduction of Freqtrade's configured limit-order queue/fill behavior.
inline Strategy001LongPortfolioAdapterResult buildStrategy001LongPortfolioEvents(
    const market::KlineSeries& minuteBars,
    const std::vector<SparrowLongExecutionEvent>& events,
    double initialEquity,
    double maxRiskFraction,
    double slippageBps,
    Strategy001LongPortfolioConfig strategyConfig = {}) {
    Strategy001LongPortfolioAdapterResult out;
    const auto fail = [&](const char* message) {
        out.valid = false; out.error = message; return out;
    };
    if (!minuteBars.isValid() || minuteBars.interval != "1m" ||
        !std::isfinite(initialEquity) || initialEquity <= 0.0 ||
        !std::isfinite(maxRiskFraction) || maxRiskFraction <= 0.0 ||
        maxRiskFraction > 1.0 || !std::isfinite(slippageBps) ||
        slippageBps < 0.0 || slippageBps >= 10000.0 ||
        !std::isfinite(strategyConfig.stoplossFraction) ||
        strategyConfig.stoplossFraction <= 0.0 || strategyConfig.stoplossFraction >= 1.0 ||
        !std::isfinite(strategyConfig.roi0) || !std::isfinite(strategyConfig.roi20) ||
        !std::isfinite(strategyConfig.roi30) || !std::isfinite(strategyConfig.roi60) ||
        strategyConfig.roi0 <= 0.0 || strategyConfig.roi20 <= 0.0 ||
        strategyConfig.roi30 <= 0.0 || strategyConfig.roi60 <= 0.0 ||
        strategyConfig.roi0 < strategyConfig.roi20 ||
        strategyConfig.roi20 < strategyConfig.roi30 ||
        strategyConfig.roi30 < strategyConfig.roi60)
        return fail("invalid_strategy001_portfolio_adapter_input");

    const double slip = slippageBps / 10000.0;
    std::uint64_t nextOrderId = 0x9000000000000000ULL;
    std::size_t previousExecutionBar = 0;
    bool first = true;
    for (const auto& event : events) {
        if (event.executionBar1m >= minuteBars.candles.size() ||
            minuteBars.candles[event.executionBar1m].openTimeMs <= event.signalCloseTimeMs ||
            (!first && event.executionBar1m < previousExecutionBar))
            return fail("invalid_or_unsorted_strategy001_execution_event");
        first = false;
        previousExecutionBar = event.executionBar1m;

        if (event.type == SparrowLongEventType::ExitLong) {
            out.exits.push_back({event.executionBar1m,
                SharedPortfolioSleeve::Trend, SharedPortfolioSide::Long,
                "strategy001_exit_signal", true});
            ++out.exitSignals;
            continue;
        }
        if (event.type != SparrowLongEventType::EnterLong)
            return fail("unknown_strategy001_event_type");

        const double rawOpen = minuteBars.candles[event.executionBar1m].open;
        const double expectedFill = rawOpen * (1.0 + slip);
        const double stopPrice = expectedFill * (1.0 - strategyConfig.stoplossFraction);
        const double riskDistance = expectedFill - stopPrice;
        if (!std::isfinite(expectedFill) || expectedFill <= 0.0 ||
            !std::isfinite(stopPrice) || stopPrice <= 0.0 ||
            !std::isfinite(riskDistance) || riskDistance <= 0.0)
            return fail("invalid_strategy001_stop_geometry");

        SharedPortfolioEntryOrder order;
        order.orderId = nextOrderId++;
        order.activationBar = event.executionBar1m;
        order.sleeve = SharedPortfolioSleeve::Trend;
        order.side = SharedPortfolioSide::Long;
        order.kind = SharedPortfolioOrderKind::MarketAtOpen;
        order.requestedQuantity = initialEquity * maxRiskFraction / riskDistance;
        order.stopPrice = stopPrice;
        order.targetPrice = 0.0;
        order.protectiveStopEnabled = true;
        order.closeOnRegimeChange = false;
        order.roiScheduleEnabled = true;
        order.roi0 = strategyConfig.roi0;
        order.roi20 = strategyConfig.roi20;
        order.roi30 = strategyConfig.roi30;
        order.roi60 = strategyConfig.roi60;
        out.orders.push_back(order);
        ++out.entrySignals;
    }
    out.valid = true;
    return out;
}

} // namespace research
