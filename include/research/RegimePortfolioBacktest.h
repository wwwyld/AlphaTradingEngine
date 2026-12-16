#pragma once

#include "market/Candle.h"
#include "market/MarketRegime.h"
#include "research/PortfolioBacktestEngine.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace research {

struct FundingEvent {
    std::int64_t timestampMs = 0;
    double markPrice = 0.0;
    double fundingRate = 0.0;
};

struct RegimeBacktestConfig {
    double initialEquity = 10000.0;
    double riskFraction = 0.01;
    double maxLeverage = 1.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
    // Research-only: delay exits after valid-to-valid regime changes by N 15m bars.
    // Unknown remains fail-closed and exits immediately. Default preserves baseline.
    std::size_t transitionExitDelayBars = 0;
    // Targeted experiment: delay only Downtrend -> Range exits.
    // Every other valid-to-valid transition retains immediate exit unless
    // the generic research delay above is explicitly enabled.
    std::size_t downtrendToRangeExitDelayBars = 0;
    // Optional conditional gate: when non-negative, apply the targeted delay
    // only if the closed-H1 decision snapshot has rangeEfficiency >= threshold.
    // Negative preserves the historical unconditional targeted-delay behavior.
    double downtrendToRangeDelayMinEfficiency = -1.0;
};

enum class BacktestSetup { Unknown, TrendCombined, TrendPullback, TrendBreakout, RangeMeanReversion };

struct TradeDecisionSnapshot {
    bool available = false;
    bool matrixEnabled = false;
    double emaFast = 0.0;
    double emaSlow = 0.0;
    double emaLong = 0.0;
    double emaLongSlope = 0.0;
    double adxProxy = 0.0;
    double atrPercent = 0.0;
    double rangeEfficiency = 0.0;
    double structureDirection = 0.0;
    double sentimentScore = 0.0;
    std::int64_t sentimentObservedAtMs = 0;
    bool sentimentAvailable = false;
    std::string trendStrength;
    std::string volatilityBand;
    std::string sentimentBand;
    std::string matrixSetup;
    std::string matrixReason;
    double initialStopPrice = 0.0;
    double initialTargetPrice = 0.0;
    double initialRewardRisk = 0.0;
    double strategySignalClose = 0.0;
    double strategyAtr = 0.0;
    double trendEma = 0.0;
    double h1FastEma = 0.0;
    double h1SlowEma = 0.0;
    double h4FastEma = 0.0;
    double h4SlowEma = 0.0;
    double priorHigh = 0.0;
    double priorLow = 0.0;
    double swingLow = 0.0;
    double swingHigh = 0.0;
    double breakoutDistanceAtr = 0.0;
    double rsi = 0.0;
    double bbLower = 0.0;
    double bbMiddle = 0.0;
    double bbUpper = 0.0;
    double previousLowerBand = 0.0;
    double previousUpperBand = 0.0;
    double stopDistanceAtr = 0.0;
    double targetDistanceAtr = 0.0;
    bool pullbackDetected = false;
    bool breakoutConfirmed = false;
    bool bandReentry = false;
};

struct RegimeBacktestTrade {
    market::Regime regime = market::Regime::Unknown;
    BacktestSetup setup = BacktestSetup::Unknown;
    std::string exitReason;
    TradeSide side = TradeSide::Flat;
    std::size_t entryBar = 0;
    std::size_t exitBar = 0;
    double quantity = 0.0;
    double riskMultiplier = 1.0;
    double entryPrice = 0.0;
    double exitPrice = 0.0;
    double grossPnl = 0.0;
    double fees = 0.0;
    double funding = 0.0;
    double netPnl = 0.0;
    TradeDecisionSnapshot decision;
};

struct RegimeBacktestResult {
    bool valid = false;
    double initialEquity = 0.0;
    double finalEquity = 0.0;
    double totalReturn = 0.0;
    double maxDrawdown = 0.0;
    double winRate = 0.0;
    double grossPnl = 0.0;
    double totalFees = 0.0;
    double totalFunding = 0.0;
    std::size_t trades = 0;
    std::size_t wins = 0;
    std::size_t stopExits = 0;
    std::size_t targetExits = 0;
    std::size_t regimeTransitions = 0;
    std::vector<RegimeBacktestTrade> ledger;
};

class RegimePortfolioBacktest {
public:
    RegimeBacktestResult run(
        const market::KlineSeries& bars,
        const std::vector<market::Regime>& regimes,
        const std::vector<BacktestSignal>& uptrendSignals,
        const std::vector<BacktestSignal>& downtrendSignals,
        const std::vector<BacktestSignal>& rangeSignals,
        const std::vector<FundingEvent>& fundingEvents,
        RegimeBacktestConfig config = {},
        const std::vector<BacktestSetup>& setups = {},
        const std::vector<TradeDecisionSnapshot>& decisionSnapshots = {}) const {
        RegimeBacktestResult out;
        out.initialEquity = config.initialEquity;
        out.finalEquity = config.initialEquity;
        const std::size_t n = bars.candles.size();
        if (!bars.isValid() || bars.interval != "15m" || n < 2 ||
            regimes.size() != n || (!setups.empty() && setups.size() != n) ||
            (!decisionSnapshots.empty() && decisionSnapshots.size() != n) || uptrendSignals.size() != n ||
            downtrendSignals.size() != n || rangeSignals.size() != n ||
            !std::isfinite(config.initialEquity) || config.initialEquity <= 0.0 ||
            !std::isfinite(config.riskFraction) || config.riskFraction <= 0.0 ||
            config.riskFraction > 1.0 || !std::isfinite(config.maxLeverage) ||
            config.maxLeverage <= 0.0 || !std::isfinite(config.takerFeeRate) ||
            config.takerFeeRate < 0.0 || config.takerFeeRate > 0.1 ||
            !std::isfinite(config.slippageBps) || config.slippageBps < 0.0 ||
            config.slippageBps >= 10000.0 ||
            !std::isfinite(config.downtrendToRangeDelayMinEfficiency) ||
            config.downtrendToRangeDelayMinEfficiency > 1.0) return out;

        for (std::size_t i = 0; i < fundingEvents.size(); ++i) {
            const auto& event = fundingEvents[i];
            if (event.timestampMs < 0 || !std::isfinite(event.markPrice) ||
                event.markPrice <= 0.0 || !std::isfinite(event.fundingRate) ||
                (i > 0 && event.timestampMs <= fundingEvents[i - 1].timestampMs))
                return out;
        }

        struct Position {
            bool open = false;
            TradeSide side = TradeSide::Flat;
            market::Regime regime = market::Regime::Unknown;
            std::size_t entryBar = 0;
            std::int64_t entryTimeMs = 0;
            double qty = 0.0;
            double entry = 0.0;
            double stop = 0.0;
            double target = 0.0;
            double entryFee = 0.0;
            double funding = 0.0;
            BacktestSetup setup = BacktestSetup::Unknown;
            double riskMultiplier = 1.0;
            TradeDecisionSnapshot decision;
            bool transitionExitPending = false;
            std::size_t transitionExitBar = 0;
        } position;

        const double slip = config.slippageBps / 10000.0;
        std::size_t fundingIndex = 0;
        double equity = config.initialEquity;
        double peak = equity;
        market::Regime previousRegime = market::Regime::Unknown;

        auto selectedSignal = [&](market::Regime regime, std::size_t index) -> const BacktestSignal& {
            if (regime == market::Regime::Uptrend) return uptrendSignals[index];
            if (regime == market::Regime::Downtrend) return downtrendSignals[index];
            return rangeSignals[index];
        };

        auto closePosition = [&](std::size_t barIndex, double rawExit, const char* exitReason, bool stopExit, bool countBarrier = true) {
            const auto& bar = bars.candles[barIndex];
            const double exit = rawExit * (position.side == TradeSide::Long ? 1.0 - slip : 1.0 + slip);
            const double exitFee = position.qty * exit * config.takerFeeRate;
            const double gross = position.qty * (position.side == TradeSide::Long
                ? exit - position.entry : position.entry - exit);
            const double fees = position.entryFee + exitFee;
            const double net = gross - fees + position.funding;
            equity += gross - exitFee; // Funding cash was booked when its event was processed.
            RegimeBacktestTrade trade;
            trade.regime = position.regime;
            trade.setup = position.setup;
            trade.exitReason = exitReason;
            trade.side = position.side;
            trade.entryBar = position.entryBar;
            trade.exitBar = barIndex;
            trade.quantity = position.qty;
            trade.riskMultiplier = position.riskMultiplier;
            trade.entryPrice = position.entry;
            trade.exitPrice = exit;
            trade.grossPnl = gross;
            trade.fees = fees;
            trade.funding = position.funding;
            trade.netPnl = net;
            trade.decision = position.decision;
            out.ledger.push_back(trade);
            out.grossPnl += gross;
            out.totalFees += fees;
            out.totalFunding += position.funding;
            if (net > 0.0) ++out.wins;
            if (countBarrier) { if (stopExit) ++out.stopExits; else ++out.targetExits; }
            position = Position{};
            peak = std::max(peak, equity);
            if (peak > 0.0) out.maxDrawdown = std::max(out.maxDrawdown, (peak - equity) / peak);
            (void)bar;
        };

        auto settleFundingThrough = [&](std::int64_t timestampMs) {
            while (fundingIndex < fundingEvents.size() &&
                   fundingEvents[fundingIndex].timestampMs <= timestampMs) {
                const auto& event = fundingEvents[fundingIndex++];
                if (position.open && event.timestampMs >= position.entryTimeMs) {
                    const double signedQty = position.side == TradeSide::Long
                        ? position.qty : -position.qty;
                    const double payment = -signedQty * event.markPrice * event.fundingRate;
                    position.funding += payment;
                    equity += payment;
                }
            }
        };

        for (std::size_t i = 0; i < n; ++i) {
            const auto& bar = bars.candles[i];
            const auto regime = regimes[i];
            if (previousRegime != market::Regime::Unknown &&
                regime != market::Regime::Unknown && regime != previousRegime)
                ++out.regimeTransitions;
            if (regime != market::Regime::Unknown) previousRegime = regime;

            // Events known to have occurred by the candle open are settled
            // before checking intrabar exits.
            settleFundingThrough(bar.openTimeMs);

            // Regime decisions from the previous close are actionable at this
            // candle open. Unknown always exits immediately. For a valid-to-valid
            // switch, an optional research delay keeps the old position open for
            // at most N 15m bars; the scheduled exit is still at a bar open.
            if (position.open && i > 0 &&
                regimes[i - 1] == market::Regime::Unknown) {
                closePosition(i, bar.open, "regime_transition", false, false);
            } else if (position.open && i > 0 &&
                       regimes[i - 1] != position.regime &&
                       !position.transitionExitPending) {
                std::size_t delayBars = config.transitionExitDelayBars;
                if (position.regime == market::Regime::Downtrend &&
                    regimes[i - 1] == market::Regime::Range &&
                    config.downtrendToRangeExitDelayBars > 0) {
                    const bool efficiencyGateDisabled =
                        config.downtrendToRangeDelayMinEfficiency < 0.0;
                    const bool efficiencyGatePassed =
                        !decisionSnapshots.empty() &&
                        decisionSnapshots[i - 1].available &&
                        decisionSnapshots[i - 1].rangeEfficiency >=
                            config.downtrendToRangeDelayMinEfficiency;
                    if (efficiencyGateDisabled || efficiencyGatePassed)
                        delayBars = config.downtrendToRangeExitDelayBars;
                }
                if (delayBars == 0) {
                    closePosition(i, bar.open, "regime_transition", false, false);
                } else {
                    position.transitionExitPending = true;
                    position.transitionExitBar = i + delayBars;
                }
            }
            if (position.open && position.transitionExitPending &&
                i >= position.transitionExitBar) {
                closePosition(i, bar.open, "regime_transition", false, false);
            }

            if (position.open) {
                const double unrealized = position.qty * (position.side == TradeSide::Long
                    ? bar.close - position.entry : position.entry - bar.close);
                const double markedEquity = equity + unrealized;
                peak = std::max(peak, markedEquity);
                if (peak > 0.0) out.maxDrawdown = std::max(out.maxDrawdown,
                    (peak - markedEquity) / peak);
                bool stopHit = false, targetHit = false;
                double exitRaw = 0.0;
                if (position.side == TradeSide::Long) {
                    stopHit = bar.open <= position.stop || bar.low <= position.stop;
                    targetHit = bar.open >= position.target || bar.high >= position.target;
                    if (stopHit) exitRaw = bar.open <= position.stop ? bar.open : position.stop;
                    else if (targetHit) exitRaw = bar.open >= position.target ? bar.open : position.target;
                } else {
                    stopHit = bar.open >= position.stop || bar.high >= position.stop;
                    targetHit = bar.open <= position.target || bar.low <= position.target;
                    if (stopHit) exitRaw = bar.open >= position.stop ? bar.open : position.stop;
                    else if (targetHit) exitRaw = bar.open <= position.target ? bar.open : position.target;
                }
                // If both barriers are touched in one candle, assume the stop
                // executes first: conservative OHLC-only ambiguity handling.
                if (stopHit || targetHit) {
                    closePosition(i, exitRaw, stopHit ? "stop_loss" : "take_profit", stopHit);
                    continue;
                }
                // An event inside this candle is charged only if OHLC confirms
                // the position survived through the candle close. If an exit
                // occurred intrabar, event timing versus the exit is unknowable.
                settleFundingThrough(bar.closeTimeMs);
                const double postFundingEquity = equity + position.qty *
                    (position.side == TradeSide::Long ? bar.close - position.entry
                                                      : position.entry - bar.close);
                peak = std::max(peak, postFundingEquity);
                if (peak > 0.0) out.maxDrawdown = std::max(out.maxDrawdown,
                    (peak - postFundingEquity) / peak);
            }

            // Signals are formed on this candle close and filled no earlier
            // than the next candle open; no same-bar look-ahead execution.
            if (position.open || i + 1 >= n || regime == market::Regime::Unknown) continue;
            const auto& signal = selectedSignal(regime, i);
            if (!signal.valid || signal.side == TradeSide::Flat ||
                !std::isfinite(signal.stopPrice) || !std::isfinite(signal.targetPrice) ||
                signal.stopPrice <= 0.0 || signal.targetPrice <= 0.0) continue;

            const auto& next = bars.candles[i + 1];
            const bool isLong = signal.side == TradeSide::Long;
            const double entry = next.open * (isLong ? 1.0 + slip : 1.0 - slip);
            if ((isLong && !(signal.stopPrice < entry && signal.targetPrice > entry)) ||
                (!isLong && !(signal.targetPrice < entry && signal.stopPrice > entry))) continue;
            const double stopFill = signal.stopPrice *
                (isLong ? 1.0 - slip : 1.0 + slip);
            // The risk fraction is an all-in stop-loss budget, including
            // adverse exit slippage and both entry/exit taker fees.
            const double riskPerUnit = std::abs(entry - stopFill) +
                (entry + stopFill) * config.takerFeeRate;
            if (riskPerUnit <= 0.0) continue;
            const double riskBudget = equity * config.riskFraction * signal.riskMultiplier;
            const double riskQty = riskBudget / riskPerUnit;
            const double leverageQty = equity * config.maxLeverage / entry;
            const double qty = std::min(riskQty, leverageQty);
            if (!std::isfinite(qty) || qty <= 0.0) continue;
            const double entryFee = qty * entry * config.takerFeeRate;
            if (equity <= entryFee) continue;
            position.open = true;
            position.side = signal.side;
            position.regime = regime;
            position.setup = setups.empty() ? (regime == market::Regime::Range ? BacktestSetup::RangeMeanReversion : BacktestSetup::TrendCombined) : setups[i];
            position.riskMultiplier = signal.riskMultiplier;
            if (!decisionSnapshots.empty()) position.decision = decisionSnapshots[i];
            position.decision.initialStopPrice = signal.stopPrice;
            position.decision.initialTargetPrice = signal.targetPrice;
            const double initialRisk = std::abs(entry - signal.stopPrice);
            const double initialReward = std::abs(signal.targetPrice - entry);
            position.decision.initialRewardRisk = initialRisk > 0.0 ? initialReward / initialRisk : 0.0;
            position.decision.strategySignalClose = signal.signalClose;
            position.decision.strategyAtr = signal.strategyAtr;
            position.decision.trendEma = signal.trendEma;
            position.decision.h1FastEma = signal.h1FastEma;
            position.decision.h1SlowEma = signal.h1SlowEma;
            position.decision.h4FastEma = signal.h4FastEma;
            position.decision.h4SlowEma = signal.h4SlowEma;
            position.decision.priorHigh = signal.priorHigh;
            position.decision.priorLow = signal.priorLow;
            position.decision.swingLow = signal.swingLow;
            position.decision.swingHigh = signal.swingHigh;
            position.decision.breakoutDistanceAtr = signal.breakoutDistanceAtr;
            position.decision.rsi = signal.rsi;
            position.decision.bbLower = signal.bbLower;
            position.decision.bbMiddle = signal.bbMiddle;
            position.decision.bbUpper = signal.bbUpper;
            position.decision.previousLowerBand = signal.previousLowerBand;
            position.decision.previousUpperBand = signal.previousUpperBand;
            position.decision.stopDistanceAtr = signal.stopDistanceAtr;
            position.decision.targetDistanceAtr = signal.targetDistanceAtr;
            position.decision.pullbackDetected = signal.pullbackDetected;
            position.decision.breakoutConfirmed = signal.breakoutConfirmed;
            position.decision.bandReentry = signal.bandReentry;
            position.entryBar = i + 1;
            position.entryTimeMs = next.openTimeMs;
            position.qty = qty;
            position.entry = entry;
            position.stop = signal.stopPrice;
            position.target = signal.targetPrice;
            position.entryFee = entryFee;
            equity -= entryFee;
        }

        // Liquidate an open position at the final close, including adverse slippage.
        if (position.open) closePosition(n - 1, bars.candles.back().close, "backtest_end", false, false);
        out.finalEquity = equity;
        out.totalReturn = equity / config.initialEquity - 1.0;
        out.trades = out.ledger.size();
        out.winRate = out.trades == 0 ? 0.0 :
            static_cast<double>(out.wins) / static_cast<double>(out.trades);
        out.valid = std::isfinite(out.finalEquity) && out.finalEquity > 0.0 &&
                    std::isfinite(out.totalReturn) && out.maxDrawdown <= 1.0;
        return out;
    }
};

} // namespace research
