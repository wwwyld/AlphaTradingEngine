#pragma once

#include "market/Candle.h"
#include "market/FundingRate.h"
#include <cstddef>
#include <string>
#include <vector>

namespace research {

enum class TradeSide { Long = 1, Short = -1 };

struct BacktestSignal {
    TradeSide side = TradeSide::Long;
    double stopLossPrice = 0.0;
    double takeProfitPrice = 0.0;
    bool valid = false;
};

struct PortfolioBacktestConfig {
    double initialBalance = 100.0;
    double riskFraction = 0.01;
    double maxLeverage = 1.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
};

struct BacktestTrade {
    TradeSide side = TradeSide::Long;
    std::int64_t entryTimeMs = 0;
    std::int64_t exitTimeMs = 0;
    double entryPrice = 0.0;
    double exitPrice = 0.0;
    double quantity = 0.0;
    double grossPnl = 0.0;
    double fees = 0.0;
    double funding = 0.0;
    double netPnl = 0.0;
    std::string exitReason;
};

struct PortfolioBacktestResult {
    bool valid = false;
    std::string error;
    double initialBalance = 0.0;
    double finalBalance = 0.0;
    double netProfit = 0.0;
    double totalReturn = 0.0;
    double maxDrawdown = 0.0;
    double winRate = 0.0;
    double profitFactor = 0.0;
    double averageWin = 0.0;
    double averageLoss = 0.0;
    double payoffRatio = 0.0;
    double totalFees = 0.0;
    double totalFunding = 0.0;
    std::size_t trades = 0;
    std::size_t wins = 0;
    std::size_t losses = 0;
    std::vector<BacktestTrade> tradeLog;
    std::vector<double> equityCurve;
};

class PortfolioBacktestEngine {
public:
    explicit PortfolioBacktestEngine(PortfolioBacktestConfig config = {});
    PortfolioBacktestResult run(const market::KlineSeries& candles,
                                const market::FundingRateSeries& funding,
                                const std::vector<BacktestSignal>& signals) const;
private:
    PortfolioBacktestConfig config_;
};

}
