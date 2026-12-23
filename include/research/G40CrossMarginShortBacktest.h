#pragma once

#include "research/G40CrossMarginShortExecution.h"
#include "research/SharedPortfolioStrategyAdapter.h"

#include <cstddef>
#include <vector>

namespace research {

struct G40CrossMarginBacktestResult {
    bool valid = false;
    std::string error;
    std::size_t sourceG9ShortSignals = 0;
    std::size_t adapterShortOrders = 0;
    G40CrossMarginResult execution;
};

// Uses the existing G9 breakout signal stream and the exact regime decisions
// supplied by the caller. It removes every long signal and supplies no grid
// schedule, then executes the remaining short orders with cross-margin sizing.
class G40CrossMarginShortBacktest {
public:
    G40CrossMarginBacktestResult run(
        const market::KlineSeries& tradeBars,
        const market::KlineSeries& markBars,
        const market::KlineSeries& m15,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& g9BreakoutSignals,
        const std::vector<SharedPortfolioFundingPoint>& funding,
        const G40CrossMarginConfig& config) const {
        G40CrossMarginBacktestResult out;
        if (!m15.isValid() || m15.interval != "15m" ||
            tradeBars.symbol != m15.symbol || markBars.symbol != m15.symbol ||
            regimes15.size() != m15.candles.size() ||
            g9BreakoutSignals.size() != m15.candles.size()) {
            out.error = "invalid_g40_g9_signal_inputs";
            return out;
        }

        std::vector<BacktestSignal> longs(m15.candles.size());
        std::vector<BacktestSignal> shorts = g9BreakoutSignals;
        for (std::size_t i = 0; i < shorts.size(); ++i) {
            const auto& signal = shorts[i];
            if (!signal.valid || signal.side != TradeSide::Short ||
                regimes15[i] != market::Regime::Downtrend) {
                shorts[i] = BacktestSignal{};
                continue;
            }
            ++out.sourceG9ShortSignals;
        }

        const std::vector<RangeGridScheduledPlan> noGrid;
        SharedPortfolioStrategyAdapter adapter;
        const auto adapted = adapter.build(
            tradeBars, m15, regimes15, longs, shorts, noGrid,
            config.initialWalletBalance, 1.0);
        if (!adapted.valid) {
            out.error = adapted.error;
            return out;
        }
        out.adapterShortOrders = adapted.orders.size();
        if (adapted.gridOrders != 0) {
            out.error = "g40_grid_orders_must_be_disabled";
            return out;
        }

        G40CrossMarginShortExecution execution;
        out.execution = execution.run(
            tradeBars, markBars, adapted.orders, adapted.regimes, funding, config);
        if (!out.execution.valid) {
            out.error = out.execution.error;
            return out;
        }
        out.valid = true;
        return out;
    }
};

} // namespace research
