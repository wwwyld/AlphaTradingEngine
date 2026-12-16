#include "research/SharedRegimeGridPortfolioBacktest.h"
#include "research/SharedRegimeGridTournamentBacktest.h"

#include <iostream>

int main() {
    market::KlineSeries minute;
    minute.symbol = "BTCUSDT";
    minute.interval = "5m";
    minute.candles.push_back({0, 299999, 100.0, 101.0, 99.0, 100.0, 5.0});

    market::KlineSeries m15;
    m15.symbol = "BTCUSDT";
    m15.interval = "15m";
    m15.candles.push_back({0, 899999, 100.0, 101.0, 99.0, 100.0, 15.0});

    market::KlineSeries h1;
    h1.symbol = "BTCUSDT";
    h1.interval = "1h";
    h1.candles.push_back({0, 3599999, 100.0, 101.0, 99.0, 100.0, 60.0});

    market::KlineSeries h4;
    h4.symbol = "BTCUSDT";
    h4.interval = "4h";
    h4.candles.push_back({0, 14399999, 100.0, 101.0, 99.0, 100.0, 240.0});

    const auto rejected = research::SharedRegimeGridPortfolioBacktest{}.run(
        minute, m15, h1, h4, {});
    if (rejected.valid ||
        rejected.error != "invalid_or_mismatched_shared_regime_grid_input")
        return 1;

    // Full causal pipeline smoke test with flat, valid multi-timeframe data.
    market::KlineSeries minuteFull;
    minuteFull.symbol = "BTCUSDT";
    minuteFull.interval = "1m";
    for (int i = 0; i < 4500; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 60000;
        minuteFull.candles.push_back(
            {open, open + 59999, 100.0, 100.0, 100.0, 100.0, 1.0});
    }

    market::KlineSeries m15Full;
    m15Full.symbol = "BTCUSDT";
    m15Full.interval = "15m";
    for (int i = 0; i < 300; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 900000;
        m15Full.candles.push_back(
            {open, open + 899999, 100.0, 100.0, 100.0, 100.0, 15.0});
    }

    market::KlineSeries h1Full;
    h1Full.symbol = "BTCUSDT";
    h1Full.interval = "1h";
    for (int i = 0; i < 75; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 3600000;
        h1Full.candles.push_back(
            {open, open + 3599999, 100.0, 100.0, 100.0, 100.0, 60.0});
    }

    market::KlineSeries h4Full;
    h4Full.symbol = "BTCUSDT";
    h4Full.interval = "4h";
    for (int i = 0; i < 18; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 14400000;
        h4Full.candles.push_back(
            {open, open + 14399999, 100.0, 100.0, 100.0, 100.0, 240.0});
    }

    research::SharedRegimeGridPortfolioBacktestConfig pipelineConfig;
    pipelineConfig.execution.initialEquity = 10000.0;
    pipelineConfig.execution.maxRiskFraction = 0.01;
    pipelineConfig.execution.maxGrossLeverage = 1.0;
    const auto pipeline = research::SharedRegimeGridPortfolioBacktest{}.run(
        minuteFull, m15Full, h1Full, h4Full, {}, pipelineConfig);
    if (!pipeline.valid || !pipeline.strategy.valid ||
        !pipeline.portfolio.valid || !pipeline.portfolio.execution.valid ||
        pipeline.portfolio.execution.initialEquity != 10000.0 ||
        pipeline.portfolio.execution.finalEquity != 10000.0)
        return 2;

    research::SharedRegimeGridTournamentConfig insufficientConfig;
    insufficientConfig.trainBars = 500;
    insufficientConfig.testBars = 5;
    const auto insufficient = research::SharedRegimeGridTournamentBacktest{}.run(
        minuteFull, m15Full, h1Full, h4Full, {}, insufficientConfig);
    if (insufficient.valid ||
        insufficient.error != "invalid_or_insufficient_tournament_input")
        return 3;

    research::SharedRegimeGridTournamentConfig tournamentConfig;
    tournamentConfig.trainBars = 10;
    tournamentConfig.testBars = 5;
    tournamentConfig.maxFolds = 2;
    const std::vector<research::FundingEvent> trainingFunding{
        {1800000, 100.0, 0.0001},
        {3600000, 100.0, 0.0002},
        {5400000, 100.0, 0.0001}
    };
    const auto tournament = research::SharedRegimeGridTournamentBacktest{}.run(
        minuteFull, m15Full, h1Full, h4Full, trainingFunding, tournamentConfig);
    if (!tournament.valid || tournament.folds != 2 ||
        !tournament.g0.valid || !tournament.g1.valid || !tournament.g2.valid ||
        !tournament.matrixGridTuned.valid ||
        !tournament.sentimentGridTuned.valid ||
        // Direction ablations must remove only the selected trend side.
        !tournament.noLongEntries.valid ||
        !tournament.noShortEntries.valid ||
        tournament.noLongEntries.trendTrades != 0 ||
        tournament.noShortEntries.trendTrades != 0 ||
        tournament.selectedGridCandidate.empty() ||
        tournament.trainingGridCandidateCount != 400 ||
        !tournament.trainingGridScoredIndependently ||
        tournament.trainingGridCandidateCount != 400 ||
        !tournament.trainingGridScoredIndependently ||
        tournament.g0.finalEquity != 10000.0 ||
        tournament.g1.finalEquity != 10000.0 ||
        tournament.g2.finalEquity != 10000.0 ||
        tournament.estimatedGridFundingCostRate <= 0.0)
        return 4;

    std::cout << "shared regime-grid portfolio backtest tests passed\\n";
    return 0;
}
