#include "research/SharedTrendGridPortfolioExecution.h"

#include <iostream>
#include <vector>

int main() {
    market::KlineSeries minute;
    minute.symbol = "BTCUSDT";
    minute.interval = "1m";
    minute.candles = {
        {0, 59999, 100.0, 104.0, 99.0, 103.2, 10.0},
        {60000, 119999, 103.2, 104.0, 100.4, 101.5, 10.0},
        {120000, 179999, 101.5, 102.0, 101.0, 101.5, 10.0}
    };

    research::SharedPortfolioEntryOrder order;
    order.orderId = 1;
    order.activationBar = 0;
    order.sleeve = research::SharedPortfolioSleeve::Trend;
    order.side = research::SharedPortfolioSide::Long;
    order.kind = research::SharedPortfolioOrderKind::MarketAtOpen;
    order.requestedQuantity = 1.0;
    order.stopPrice = 95.0;
    order.targetPrice = 103.0;

    research::SharedPortfolioExecutionConfig config;
    config.initialEquity = 10000.0;
    config.maxRiskFraction = 0.01;
    config.maxGrossLeverage = 1.0;
    config.takerFeeRate = 0.0005;
    config.slippageBps = 2.0;
    config.enableTrailingProfitProtection = true;
    config.positionProfitConfig.activationR = 0.5;
    config.positionProfitConfig.trailingDistanceR = 0.5;
    config.positionProfitConfig.minimumLockedProfitR = 0.05;

    const auto result = research::SharedTrendGridPortfolioExecution{}.run(
        minute, {order}, {}, {}, config);

    if (!result.valid) {
        std::cerr << "backtest failed: " << result.error << '\n';
        return 1;
    }
    if (result.trades.size() != 1) {
        std::cerr << "expected exactly one closed trade\n";
        return 2;
    }
    const auto& trade = result.trades.front();
    if (trade.exitReason != "trailing_profit_stop") {
        std::cerr << "unexpected exit reason: " << trade.exitReason << '\n';
        return 3;
    }
    if (!trade.trailingProfitActivated || trade.trailingStopPriceAtExit <= trade.initialStopPrice) {
        std::cerr << "trailing state was not captured in the trade ledger\n";
        return 4;
    }
    if (trade.exitBar != 1 || trade.netPnl <= 0.0) {
        std::cerr << "expected next-bar trailing exit with positive net PnL, got "
                  << trade.netPnl << '\n';
        return 5;
    }

    // The baseline path must remain unchanged when the feature flag is off:
    // the same order uses its fixed target/initial stop behavior.
    config.enableTrailingProfitProtection = false;
    const auto baseline = research::SharedTrendGridPortfolioExecution{}.run(
        minute, {order}, {}, {}, config);
    if (!baseline.valid || baseline.trades.size() != 1 ||
        baseline.trades.front().exitReason != "entry_bar_target" ||
        baseline.trades.front().exitBar != 0) {
        std::cerr << "disabled trailing mode changed baseline target behavior\n";
        return 6;
    }

    std::cout << "trailing profit portfolio integration tests passed\n";
    return 0;
}
