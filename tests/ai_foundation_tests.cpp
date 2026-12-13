#include "organization/AgentManager.h"
#include "organization/TaskScheduler.h"
#include "research/BacktestEngine.h"
#include "research/FactorEngine.h"
#include "research/PortfolioAllocator.h"
#include "research/ResearchPipeline.h"
#include "research/RiskEvaluator.h"
#include "research/StrategyEvaluator.h"
#include "research/TrendPullbackBreakoutStrategy.h"
#include "research/SignalAdapter.h"
#include "execution/PaperTradingSession.h"
#include "research/StrategyRegistry.h"
#include "research/WalkForwardEngine.h"
#include "simulation/AgentTrader.h"
#include "simulation/SimulationEngine.h"

#include <cassert>
#include <cmath>
#include <vector>

int main()
{
    organization::AgentManager agents;
    assert(agents.registerAgent({"research-1", "Researcher", organization::AgentRole::RESEARCHER}));
    assert(!agents.registerAgent({"research-1", "Duplicate", organization::AgentRole::RESEARCHER}));
    assert(agents.setAvailability("research-1", false));

    organization::TaskScheduler scheduler;
    assert(scheduler.submit({"task-1", "Run experiment", 10}));
    assert(scheduler.submit({"task-2", "Lower priority", 1}));
    const auto task = scheduler.next();
    assert(task.has_value());
    assert(task->id == "task-1");
    assert(scheduler.complete(task->id));
    const auto nextTask = scheduler.next();
    assert(nextTask.has_value());
    assert(nextTask->id == "task-2");

    research::TrendPullbackBreakoutConfig strategyConfig;
    strategyConfig.trendFastEma = 2;
    strategyConfig.trendSlowEma = 3;
    strategyConfig.pullbackEma = 2;
    strategyConfig.atrPeriod = 2;
    strategyConfig.pullbackLookback = 2;
    strategyConfig.breakoutLookback = 2;
    strategyConfig.atrStopMultiplier = 1.5;
    strategyConfig.rewardRisk = 2.0;
    strategyConfig.minAtrPercent = 0.0;

    market::KlineSeries m15{"BTCUSDT", "15m", {
        {1000, 1999, 100.0, 101.0, 99.0, 100.0, 1.0},
        {2000, 2999, 100.0, 103.0, 99.0, 102.0, 1.0},
        {3000, 3999, 102.0, 103.0, 100.0, 101.0, 1.0},
        {4000, 4999, 101.0, 103.0, 101.0, 102.0, 1.0},
        {5000, 5999, 102.0, 102.0, 100.0, 101.0, 1.0},
        {6000, 6999, 102.0, 105.0, 101.0, 104.0, 1.0}
    }};
    market::KlineSeries h1{"BTCUSDT", "1h", {
        {1000, 1999, 99.0, 101.0, 98.0, 100.0, 1.0},
        {2000, 2999, 100.0, 102.0, 99.0, 101.0, 1.0},
        {3000, 3999, 101.0, 103.0, 100.0, 102.0, 1.0},
        {4000, 4999, 102.0, 104.0, 101.0, 103.0, 1.0},
        {5000, 5999, 103.0, 105.0, 102.0, 104.0, 1.0}
    }};
    market::KlineSeries h4 = h1;
    h4.interval = "4h";
    const auto signals = research::TrendPullbackBreakoutStrategy(strategyConfig).generate(m15, h1, h4);
    assert(signals.size() == m15.candles.size());
    assert(signals.back().valid);
    assert(signals.back().side == research::TradeSide::Long);
    assert(signals.back().stopPrice > 0.0 && signals.back().stopPrice < m15.candles.back().close);
    assert(signals.back().targetPrice > m15.candles.back().close);
    risk::PositionSizingConfig signalSizing;
    signalSizing.quantityStep = 0.0001;
    signalSizing.minQuantity = 0.0001;
    const auto managedSignal = research::makeRiskManagedSignal(
        "BTCUSDT", signals.back(), m15.candles.back().close, 100.0, signalSizing);
    assert(managedSignal.has_value());
    assert(managedSignal->action == SignalAction::BUY);
    assert(managedSignal->qty > 0.0);
    assert(managedSignal->stopPrice == signals.back().stopPrice);
    assert(managedSignal->targetPrice == signals.back().targetPrice);
    assert(managedSignal->qty * managedSignal->stopPrice < 100.0);

    account::AccountManager sessionAccount(100.0);
    Execution sessionExecution("test_paper_session_state.csv");
    execution::PaperSessionConfig paperConfig;
    paperConfig.strategy = strategyConfig;
    paperConfig.sizing.quantityStep = 0.0001;
    paperConfig.sizing.minQuantity = 0.0001;
    execution::PaperTradingSession paperSession(sessionAccount, sessionExecution, paperConfig);
    const auto entryResult = paperSession.onMarketData(m15, h1, h4, 104.0, "entry");
    assert(entryResult.acted && entryResult.entered && !entryResult.exited);
    assert(sessionAccount.positions().get("BTCUSDT") != nullptr);
    const auto duplicateEntry = paperSession.onMarketData(m15, h1, h4, 104.0, "same-candle");
    assert(!duplicateEntry.acted);
    const auto stopResult = paperSession.onMarketData(
        m15, h1, h4, signals.back().stopPrice - 0.1, "stop");
    assert(stopResult.acted && stopResult.exited && !stopResult.entered);
    const auto* closedPosition = sessionAccount.positions().get("BTCUSDT");
    assert(closedPosition == nullptr || std::abs(closedPosition->quantity) < 1e-12);
    assert(std::abs(sessionAccount.pnl().unrealizedPnL) < 1e-12);
    assert(sessionAccount.pnl().totalFees > 0.0);
    assert(std::isfinite(sessionAccount.account().equity));
    assert(sessionAccount.account().equity > 0.0);
    assert(std::abs(sessionAccount.account().margin) < 1e-12);
    assert(std::abs(sessionAccount.account().equity -
        (100.0 + sessionAccount.pnl().realizedPnL - sessionAccount.pnl().totalFees)) < 1e-8);

    // Exercise the take-profit branch independently from the stop-loss branch.
    account::AccountManager targetAccount(100.0);
    Execution targetExecution("test_paper_target_state.csv");
    execution::PaperTradingSession targetSession(targetAccount, targetExecution, paperConfig);
    const auto targetEntry = targetSession.onMarketData(m15, h1, h4, 104.0, "target-entry");
    assert(targetEntry.entered);
    const auto targetExit = targetSession.onMarketData(
        m15, h1, h4, signals.back().targetPrice + 0.1, "target-exit");
    assert(targetExit.acted && targetExit.exited);
    const auto* targetClosedPosition = targetAccount.positions().get("BTCUSDT");
    assert(targetClosedPosition == nullptr || std::abs(targetClosedPosition->quantity) < 1e-12);
    assert(targetAccount.pnl().totalFees > targetEntry.fee);
    assert(std::isfinite(targetAccount.pnl().realizedPnL));
    assert(std::abs(targetAccount.pnl().unrealizedPnL) < 1e-12);
    assert(std::abs(targetAccount.account().equity -
        (100.0 + targetAccount.pnl().realizedPnL - targetAccount.pnl().totalFees)) < 1e-8);

    // Invalid symbol/market data must fail closed without creating an order.
    account::AccountManager invalidAccount(100.0);
    Execution invalidExecution("test_paper_invalid_state.csv");
    execution::PaperTradingSession invalidSession(invalidAccount, invalidExecution, paperConfig);
    auto invalidM15 = m15;
    invalidM15.symbol = "ETHUSDT";
    const auto invalidResult = invalidSession.onMarketData(invalidM15, h1, h4, 104.0, "invalid");
    assert(!invalidResult.acted);
    assert(invalidExecution.openOrders().empty());
    assert(invalidAccount.positions().get("BTCUSDT") == nullptr);

    // A pre-existing position without restored stop/target state must not be traded.
    account::AccountManager unprotectedAccount(100.0);
    account::FillEvent preExisting;
    preExisting.symbol = "BTCUSDT";
    preExisting.quantity = 0.0001;
    preExisting.price = 100.0;
    preExisting.isBuy = true;
    unprotectedAccount.onFill(preExisting);
    Execution unprotectedExecution("test_paper_unprotected_state.csv");
    execution::PaperTradingSession unprotectedSession(
        unprotectedAccount, unprotectedExecution, paperConfig);
    const auto unprotectedResult = unprotectedSession.onMarketData(
        m15, h1, h4, 104.0, "unprotected");
    assert(!unprotectedResult.acted);
    assert(unprotectedResult.reason.find("no persisted protection") != std::string::npos);
    assert(unprotectedExecution.openOrders().empty());

    research::Experiment experiment;
    experiment.id = "exp-1";
    experiment.hypothesis = "positive observations should have positive average return";
    experiment.observations = {
        {"BTCUSDT", "momentum", 0.02, "t1"},
        {"BTCUSDT", "momentum", -0.01, "t2"},
        {"BTCUSDT", "momentum", 0.03, "t3"}
    };
    const auto result = research::ResearchPipeline{}.evaluate(experiment);
    assert(result.valid);
    assert(result.observations == 3);
    assert(result.winRate > 0.66 && result.winRate < 0.67);
    assert(result.maxDrawdown > 0.0);

    research::Experiment emptyId = experiment;
    emptyId.id.clear();
    assert(!research::ResearchPipeline{}.evaluate(emptyId).valid);

    research::Experiment invalid = experiment;
    invalid.observations[0].value = std::nan("");
    assert(!research::ResearchPipeline{}.evaluate(invalid).valid);

    const auto backtest = research::BacktestEngine{}.run({
        {"t1", 0.02}, {"t2", -0.01}, {"t3", 0.03}
    });
    assert(backtest.valid);
    assert(backtest.observations == 3);
    assert(backtest.totalReturn > 0.039);
    assert(backtest.volatility > 0.0);
    assert(backtest.winRate > 0.66 && backtest.winRate < 0.67);

    const auto invalidBacktest = research::BacktestEngine{}.run({{"t1", -1.0}});
    assert(!invalidBacktest.valid);

    const auto factor = research::FactorEngine{}.evaluate({
        {"BTCUSDT", "t1", 1.0, 0.02},
        {"BTCUSDT", "t2", 2.0, 0.04},
        {"BTCUSDT", "t3", 3.0, 0.06}
    });
    assert(factor.valid);
    assert(factor.observations == 3);
    assert(std::abs(factor.correlation - 1.0) < 1e-9);

    const auto score = research::StrategyEvaluator{}.evaluate(backtest);
    assert(score.valid);
    assert(score.totalReturn == backtest.totalReturn);
    assert(std::isfinite(score.score));

    const auto risk = research::RiskEvaluator{}.evaluate(
        backtest.maxDrawdown, backtest.volatility, backtest.winRate,
        {.maxDrawdown = 0.20, .maxVolatility = 0.10, .minWinRate = 0.45});
    assert(risk.acceptable);

    const auto rejectedRisk = research::RiskEvaluator{}.evaluate(
        0.30, backtest.volatility, backtest.winRate);
    assert(!rejectedRisk.acceptable);
    assert(!rejectedRisk.drawdownOk);

    research::StrategyRegistry registry;
    assert(registry.registerStrategy({"momentum-v1", "Momentum", 0.8, true}));
    assert(!registry.registerStrategy({"momentum-v1", "Duplicate", 0.5, true}));
    assert(registry.find("momentum-v1") != nullptr);
    assert(registry.setEnabled("momentum-v1", false));
    assert(registry.enabledStrategies().empty());
    assert(registry.setEnabled("momentum-v1", true));
    assert(registry.enabledStrategies().size() == 1);

    const auto allocations = research::PortfolioAllocator{}.allocate({
        {"momentum-v1", 0.8}, {"mean-reversion-v1", 0.2}
    });
    assert(allocations.size() == 2);
    assert(std::abs(allocations[0].weight + allocations[1].weight - 1.0) < 1e-9);

    const std::vector<research::BacktestPoint> points = {
        {"t1", 0.01}, {"t2", -0.005}, {"t3", 0.02},
        {"t4", -0.01}, {"t5", 0.015}, {"t6", 0.01}
    };
    const auto ranges = research::WalkForwardEngine{}.windows(points.size(), 3, 2);
    assert(ranges.size() == 2);
    assert(ranges[0].trainStart == 0 && ranges[0].trainEnd == 3);
    assert(ranges[0].testStart == 3 && ranges[0].testEnd == 5);
    const auto walkForward = research::WalkForwardEngine{}.evaluate(points, 3, 2);
    assert(walkForward.valid);
    assert(walkForward.windows == 2);
    assert(walkForward.aggregate.observations == 4);
    assert(research::WalkForwardEngine{}.windows(5, 0, 2).empty());

    const std::vector<simulation::MarketTick> ticks = {
        {"BTCUSDT", 100.0, 1.0, "t1"},
        {"BTCUSDT", 101.0, 1.2, "t2"},
        {"BTCUSDT", 102.0, 1.4, "t3"}
    };
    simulation::SimulationEngine engine({2});
    std::size_t seen = 0;
    assert(engine.run(ticks, [&](const simulation::MarketTick&) { ++seen; }) == 2);
    assert(seen == 2);

    simulation::AgentTrader trader("agent-1");
    const auto order = trader.decide(ticks.front());
    assert(order.agentId == "agent-1");
    assert(order.symbol == "BTCUSDT");
    assert(order.action == simulation::AgentAction::HOLD);

    return 0;
}
