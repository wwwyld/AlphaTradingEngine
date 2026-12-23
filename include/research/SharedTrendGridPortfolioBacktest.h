#pragma once

#include "research/SharedPortfolioStrategyAdapter.h"
#include "research/SharedTrendGridPortfolioExecution.h"

#include <string>
#include <vector>

namespace research {

struct SharedTrendGridPortfolioBacktestResult {
    bool valid = false;
    std::string error;
    SharedPortfolioStrategyAdapterResult adapted;
    SharedPortfolioExecutionResult execution;
};

// Thin composition boundary: causal signal/plan generation remains upstream;
// this class guarantees that trend and grid orders enter one 1m execution
// engine, one account, one risk budget, and one ledger.
class SharedTrendGridPortfolioBacktest {
public:
    SharedTrendGridPortfolioBacktestResult run(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& uptrendSignals,
        const std::vector<BacktestSignal>& downtrendSignals,
        const std::vector<RangeGridScheduledPlan>& gridSchedule,
        const std::vector<SharedPortfolioFundingPoint>& funding = {},
        SharedPortfolioExecutionConfig config = {},
        const std::vector<SharedPortfolioEntryOrder>& additionalOrders = {},
        const std::vector<SharedPortfolioStrategyExitEvent>& strategyExits = {},
        const std::vector<BacktestSignal>& unknownLongSignals = {}) const {
        SharedTrendGridPortfolioBacktestResult out;
        out.adapted = SharedPortfolioStrategyAdapter{}.build(
            minuteBars, m15, regimes15, uptrendSignals, downtrendSignals,
            gridSchedule, config.initialEquity, config.maxRiskFraction,
            unknownLongSignals);
        if (!out.adapted.valid) {
            out.error = out.adapted.error;
            return out;
        }
        out.adapted.orders.insert(out.adapted.orders.end(),
            additionalOrders.begin(), additionalOrders.end());
        std::stable_sort(out.adapted.orders.begin(), out.adapted.orders.end(),
            [](const SharedPortfolioEntryOrder& a, const SharedPortfolioEntryOrder& b) {
                if (a.activationBar != b.activationBar)
                    return a.activationBar < b.activationBar;
                return a.orderId < b.orderId;
            });
        out.execution = SharedTrendGridPortfolioExecution{}.run(
            minuteBars, out.adapted.orders, out.adapted.regimes, funding,
            config, strategyExits);
        if (!out.execution.valid) {
            out.error = out.execution.error;
            return out;
        }
        out.valid = true;
        return out;
    }
};

} // namespace research
