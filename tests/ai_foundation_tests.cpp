#include "organization/AgentManager.h"
#include "organization/TaskScheduler.h"
#include "research/BacktestEngine.h"
#include "research/FactorEngine.h"
#include "research/PortfolioAllocator.h"
#include "research/ResearchPipeline.h"
#include "research/RiskEvaluator.h"
#include "research/StrategyEvaluator.h"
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
        {"t4", -0.01}, {"t5", 0.015}, {"t6", 0.01}, {"t7", 0.005}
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
