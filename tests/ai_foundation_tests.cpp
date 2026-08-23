#include "organization/AgentManager.h"
#include "organization/TaskScheduler.h"
#include "research/BacktestEngine.h"
#include "research/ResearchPipeline.h"
#include "research/StrategyRegistry.h"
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

    research::StrategyRegistry registry;
    assert(registry.registerStrategy({"momentum-v1", "Momentum", 0.8, true}));
    assert(!registry.registerStrategy({"momentum-v1", "Duplicate", 0.5, true}));
    assert(registry.find("momentum-v1") != nullptr);
    assert(registry.setEnabled("momentum-v1", false));
    assert(registry.enabledStrategies().empty());
    assert(registry.setEnabled("momentum-v1", true));
    assert(registry.enabledStrategies().size() == 1);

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
