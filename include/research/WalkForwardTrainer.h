#pragma once
#include "research/PortfolioBacktestEngine.h"
#include "research/TrendPullbackBreakoutStrategy.h"
#include <cstddef>
#include <string>
#include <vector>
namespace research {
struct WalkForwardTrainerConfig {
    std::size_t trainBars = 180 * 96;
    std::size_t testBars = 30 * 96;
    std::size_t stepBars = 30 * 96;
    std::size_t minimumTrainTrades = 8;
};
struct WalkForwardFold {
    std::size_t trainStart = 0, trainEnd = 0, testStart = 0, testEnd = 0;
    TrendPullbackBreakoutConfig selected;
    PortfolioBacktestResult train;
    PortfolioBacktestResult test;
    double selectionScore = 0.0;
};
struct WalkForwardTrainingResult {
    bool valid = false;
    std::string error;
    std::vector<WalkForwardFold> folds;
    double initialBalance = 0.0;
    double finalBalance = 0.0;
    std::size_t outOfSampleTrades = 0;
    double maxOutOfSampleDrawdown = 0.0;
};
class WalkForwardTrainer {
public:
    explicit WalkForwardTrainer(WalkForwardTrainerConfig config = {});
    WalkForwardTrainingResult run(const market::KlineSeries& m15,
                                  const market::KlineSeries& h1,
                                  const market::KlineSeries& h4,
                                  const market::FundingRateSeries& funding,
                                  PortfolioBacktestConfig backtestConfig = {}) const;
private:
    WalkForwardTrainerConfig config_;
};
}
