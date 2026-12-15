#pragma once

#include "account/AccountManager.h"
#include "core/PositionSizer.h"
#include "execution/PaperBroker.h"
#include "market/AdaptiveStrategyRouter.h"
#include "market/MarketSentiment.h"
#include "market/RegimeClassifier.h"
#include "research/SignalAdapter.h"
#include "research/NetRiskReward.h"
#include "research/RangeMeanReversionStrategy.h"
#include "research/TrendPullbackBreakoutStrategy.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace execution {

struct PaperSessionConfig {
    research::TrendPullbackBreakoutConfig strategy;
    research::RangeMeanReversionConfig rangeStrategy;
    market::RegimeStateMachineConfig regimeStateMachine;
    market::DecisionMatrixConfig decisionMatrix;
    risk::PositionSizingConfig sizing;
    PaperExecutionConfig execution;
};

struct PaperSessionCheckpointState {
    bool protectionActive = false;
    double stopPrice = 0.0;
    double targetPrice = 0.0;
    std::int64_t lastEntrySignalTime = -1;
};

struct PaperSessionResult {
    bool acted = false;
    bool entered = false;
    bool exited = false;
    double quantity = 0.0;
    double fillPrice = 0.0;
    double fee = 0.0;
    double netRRExFunding = 0.0;
    std::string reason;
};

class PaperTradingSession {
public:
    PaperTradingSession(account::AccountManager& account,
                        Execution& execution,
                        PaperSessionConfig config = {})
        : account_(account), execution_(execution), config_(config),
          pullbackStrategy_(trendConfig(config.strategy, research::TrendEntryMode::PullbackOnly)),
          breakoutStrategy_(trendConfig(config.strategy, research::TrendEntryMode::BreakoutOnly)),
          rangeStrategy_(config.rangeStrategy),
          router_(config.regimeStateMachine, config.decisionMatrix) {}

    // Caller supplies a real, timestamped observation; no synthetic value is assumed.
    void updateMarketSentiment(const market::MarketSentiment& sentiment) {
        sentiment_ = sentiment;
    }

    PaperSessionResult onMarketData(const market::KlineSeries& m15,
                                    const market::KlineSeries& h1,
                                    const market::KlineSeries& h4,
                                    double markPrice,
                                    const std::string& timestamp) {
        PaperSessionResult result;
        if (!m15.isValid() || !h1.isValid() || !h4.isValid() ||
            m15.symbol != "BTCUSDT" || h1.symbol != "BTCUSDT" ||
            h4.symbol != "BTCUSDT" || !std::isfinite(markPrice) || markPrice <= 0.0) {
            result.reason = "invalid market data; paper session fail-closed";
            return result;
        }

        account_.markToMarket("BTCUSDT", markPrice);
        const auto* position = account_.positions().get("BTCUSDT");
        const double currentQty = position == nullptr ? 0.0 : position->quantity;

        const std::int64_t nowMs = parseTimestampMs(timestamp);
        const std::int64_t closed1hTime = h1.candles.back().closeTimeMs;
        if (closed1hTime > lastRegimeCloseTime_) {
            const auto update = router_.updateFromCandles(classifier_, h1, h4, closed1hTime, true);
            if (update.accepted) lastRegimeCloseTime_ = closed1hTime;
        }
        market::HandoffContext handoffContext;
        handoffContext.positionFlat = std::abs(currentQty) <= 1e-12;
        handoffContext.existingPositionProtected = protectionActive_;
        handoffContext.openOrdersReconciled = execution_.openOrders().empty();
        const auto route = router_.evaluate(sentiment_, nowMs, handoffContext);

        if (std::abs(currentQty) > 1e-12) {
            if (!protectionActive_) {
                result.reason = "open position has no persisted protection; manual review required";
                return result;
            }
            const bool longPosition = currentQty > 0.0;
            const bool stopHit = longPosition ? markPrice <= stopPrice_ : markPrice >= stopPrice_;
            const bool targetHit = longPosition ? markPrice >= targetPrice_ : markPrice <= targetPrice_;
            if (!stopHit && !targetHit) {
                result.reason = "position protected; no exit trigger";
                return result;
            }

            Signal exitSignal;
            exitSignal.symbol = "BTCUSDT";
            exitSignal.action = longPosition ? SignalAction::SELL : SignalAction::BUY;
            exitSignal.qty = std::abs(currentQty);
            exitSignal.reason = stopHit ? "protective_stop_triggered" : "profit_target_triggered";
            const auto fill = broker_.execute(execution_, account_, exitSignal, markPrice, timestamp, config_.execution);
            if (!fill.approved) {
                result.reason = fill.reason;
                return result;
            }
            protectionActive_ = false;
            result.acted = true;
            result.exited = true;
            result.quantity = exitSignal.qty;
            result.fillPrice = fill.fillPrice;
            result.fee = fill.fee;
            result.reason = stopHit ? "protective stop executed" : "profit target executed";
            return result;
        }

        if (m15.candles.back().closeTimeMs <= lastEntrySignalTime_) {
            result.reason = "15m candle already evaluated";
            return result;
        }
        lastEntrySignalTime_ = m15.candles.back().closeTimeMs;
        if (!route.newEntriesAllowed) {
            result.reason = std::string("regime router blocked new entry: ") + route.reason;
            return result;
        }
        std::vector<research::BacktestSignal> candidates;
        if (route.matrix.setup == market::MatrixSetup::RangeMeanReversion)
            candidates = rangeStrategy_.generate(m15, h1, h4);
        else if (route.matrix.setup == market::MatrixSetup::TrendBreakout)
            candidates = breakoutStrategy_.generate(m15, h1, h4);
        else if (route.matrix.setup == market::MatrixSetup::TrendPullback)
            candidates = pullbackStrategy_.generate(m15, h1, h4);
        if (candidates.empty() || !candidates.back().valid) {
            result.reason = "no closed-candle strategy signal";
            return result;
        }
        const bool candidateLong = candidates.back().side == research::TradeSide::Long;
        if ((route.regime == market::Regime::Uptrend && !candidateLong) ||
            (route.regime == market::Regime::Downtrend && candidateLong)) {
            result.reason = "signal direction does not match confirmed market regime";
            return result;
        }
        auto sizing = config_.sizing;
        // Keep the pre-trade loss estimate aligned with the actual PAPER fill model.
        sizing.takerFeeRate = config_.execution.takerFeeRate;
        sizing.slippageBps = config_.execution.slippageBps;
        sizing.riskMultiplier = route.matrix.riskMultiplier;
        const auto signal = research::makeRiskManagedSignal(
            "BTCUSDT", candidates.back(), markPrice, account_.account().equity, sizing);
        if (!signal.has_value()) {
            result.reason = "strategy signal rejected by risk sizing";
            return result;
        }

        research::NetRiskRewardInput costInput;
        costInput.quantity = signal->qty;
        costInput.entryPrice = markPrice;
        costInput.stopPrice = signal->stopPrice;
        costInput.targetPrice = signal->targetPrice;
        costInput.takerFeeRate = config_.execution.takerFeeRate;
        costInput.slippageBps = config_.execution.slippageBps;
        // Funding is deliberately not guessed: this diagnostic excludes funding
        // until a defensible holding-period estimate is available.
        const auto netCost = research::calculateNetRiskReward(costInput);
        if (!netCost.valid) {
            result.reason = std::string("entry rejected after fee/slippage net-RR check: ") + netCost.reason;
            return result;
        }
        result.netRRExFunding = netCost.netRR;

        const auto fill = broker_.execute(execution_, account_, *signal, markPrice, timestamp, config_.execution);
        if (!fill.approved) {
            result.reason = fill.reason;
            return result;
        }
        stopPrice_ = signal->stopPrice;
        targetPrice_ = signal->targetPrice;
        protectionActive_ = true;
        result.acted = true;
        result.entered = true;
        result.quantity = signal->qty;
        result.fillPrice = fill.fillPrice;
        result.fee = fill.fee;
        result.reason = "risk-sized paper entry completed";
        return result;
    }

    PaperSessionCheckpointState checkpointState() const {
        return {protectionActive_, stopPrice_, targetPrice_, lastEntrySignalTime_};
    }

    bool restoreCheckpointState(const PaperSessionCheckpointState& state, double positionQty) {
        if (!std::isfinite(state.stopPrice) || !std::isfinite(state.targetPrice)) return false;
        const bool hasPosition = std::abs(positionQty) > 1e-12;
        if (hasPosition && (!state.protectionActive || state.stopPrice <= 0.0 || state.targetPrice <= 0.0))
            return false;
        if (!hasPosition && state.protectionActive) return false;
        protectionActive_ = state.protectionActive;
        stopPrice_ = state.stopPrice;
        targetPrice_ = state.targetPrice;
        lastEntrySignalTime_ = state.lastEntrySignalTime;
        return true;
    }

private:
    static research::TrendPullbackBreakoutConfig trendConfig(
        research::TrendPullbackBreakoutConfig config, research::TrendEntryMode mode) {
        config.entryMode = mode;
        return config;
    }

    static std::int64_t parseTimestampMs(const std::string& timestamp) {
        try {
            std::size_t parsed = 0;
            const auto value = std::stoll(timestamp, &parsed);
            return parsed == timestamp.size() && value > 0 ? value : 0;
        } catch (...) {
            return 0;
        }
    }

    account::AccountManager& account_;
    Execution& execution_;
    PaperSessionConfig config_;
    research::TrendPullbackBreakoutStrategy pullbackStrategy_;
    research::TrendPullbackBreakoutStrategy breakoutStrategy_;
    research::RangeMeanReversionStrategy rangeStrategy_;
    market::RegimeClassifier classifier_;
    market::AdaptiveStrategyRouter router_;
    market::MarketSentiment sentiment_;
    std::int64_t lastRegimeCloseTime_ = -1;
    PaperBroker broker_;
    bool protectionActive_ = false;
    double stopPrice_ = 0.0;
    double targetPrice_ = 0.0;
    std::int64_t lastEntrySignalTime_ = -1;
};

} // namespace execution
