#pragma once
#include "market/MarketRegime.h"
#include "market/MarketSentiment.h"
#include "market/RegimeClassifier.h"
#include "market/RegimeStateMachine.h"
#include "market/StrategyHandoff.h"
namespace market {
struct RouterDecision {
    Regime regime = Regime::Unknown;
    StrategyId strategy = StrategyId::None;
    SentimentAssessment sentiment;
    bool newEntriesAllowed = false;
    bool transitionPending = false;
    const char* reason = "not_evaluated";
};
// The router coordinates classification state, sentiment risk scaling and safe
// handoff permissions. It does not place orders or override the RiskManager.
class AdaptiveStrategyRouter {
public:
    explicit AdaptiveStrategyRouter(RegimeStateMachineConfig config = {})
        : stateMachine_(config) {}
    RegimeUpdate updateRegime(const RegimeScores& scores, std::int64_t closed1hTimeMs,
                              bool closedBar = true) {
        auto update = stateMachine_.update(scores, closed1hTimeMs, closedBar);
        if (update.changed) handoff_.request(update.current);
        return update;
    }
    RegimeUpdate updateFromCandles(const RegimeClassifier& classifier,
                                   const KlineSeries& h1, const KlineSeries& h4,
                                   std::int64_t closed1hTimeMs, bool closedBar = true) {
        if (!h1.isValid() || !h4.isValid()) return RegimeUpdate{};
        return updateRegime(classifier.score(h1, h4), closed1hTimeMs, closedBar);
    }
    void requestHandoff(Regime regime) { handoff_.request(regime); }
    RouterDecision evaluate(const MarketSentiment& sentiment, std::int64_t nowMs,
                            const HandoffContext& context) {
        RouterDecision d;
        d.regime = stateMachine_.current();
        d.strategy = strategyForRegime(d.regime);
        d.sentiment = assessSentiment(sentiment, nowMs);
        const auto permission = handoff_.evaluate(context);
        d.newEntriesAllowed = permission.canOpenNewPosition &&
                              d.strategy != StrategyId::None;
        d.transitionPending = permission.handoffPending;
        d.reason = context.riskHalted ? "risk_halted"
                 : !d.sentiment.valid ? "sentiment_unavailable_neutral_fallback"
                 : d.transitionPending ? "strategy_handoff_pending"
                 : d.newEntriesAllowed ? "ready" : "no_active_strategy";
        return d;
    }
    const RegimeStateMachine& stateMachine() const { return stateMachine_; }
    const StrategyHandoffController& handoff() const { return handoff_; }
private:
    RegimeStateMachine stateMachine_;
    StrategyHandoffController handoff_;
};
} // namespace market
