#include "research/RangeMeanReversionStrategy.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace research {
namespace {
double mean(const std::vector<market::Candle>& candles, std::size_t begin, std::size_t end) {
    double sum = 0.0;
    for (std::size_t i = begin; i < end; ++i) sum += candles[i].close;
    return sum / static_cast<double>(end - begin);
}

double deviation(const std::vector<market::Candle>& candles, std::size_t begin,
                 std::size_t end, double average) {
    double sum = 0.0;
    for (std::size_t i = begin; i < end; ++i) {
        const double delta = candles[i].close - average;
        sum += delta * delta;
    }
    return std::sqrt(sum / static_cast<double>(end - begin));
}

double rsi(const std::vector<market::Candle>& candles, std::size_t end, std::size_t period) {
    if (end < period) return std::numeric_limits<double>::quiet_NaN();
    double gains = 0.0, losses = 0.0;
    for (std::size_t i = end - period + 1; i <= end; ++i) {
        const double change = candles[i].close - candles[i - 1].close;
        if (change > 0.0) gains += change;
        else losses -= change;
    }
    if (losses <= 1e-12) return gains > 0.0 ? 100.0 : 50.0;
    const double rs = (gains / static_cast<double>(period)) /
                      (losses / static_cast<double>(period));
    return 100.0 - 100.0 / (1.0 + rs);
}

double atr(const std::vector<market::Candle>& candles, std::size_t end, std::size_t period) {
    if (end < period) return std::numeric_limits<double>::quiet_NaN();
    double sum = 0.0;
    for (std::size_t i = end - period + 1; i <= end; ++i) {
        const auto& c = candles[i];
        const auto& prev = candles[i - 1];
        sum += std::max({c.high - c.low, std::abs(c.high - prev.close),
                         std::abs(c.low - prev.close)});
    }
    return sum / static_cast<double>(period);
}
} // namespace

RangeMeanReversionStrategy::RangeMeanReversionStrategy(RangeMeanReversionConfig config)
    : config_(config) {}

std::vector<BacktestSignal> RangeMeanReversionStrategy::generate(
    const market::KlineSeries& m15, const market::KlineSeries& h1,
    const market::KlineSeries& h4) const {
    std::vector<BacktestSignal> signals(m15.candles.size());
    if (!m15.isValid() || !h1.isValid() || !h4.isValid() ||
        m15.symbol != h1.symbol || m15.symbol != h4.symbol ||
        config_.bandPeriod < 2 || config_.bandDeviation <= 0.0 ||
        config_.rsiPeriod == 0 || config_.atrPeriod == 0 ||
        config_.stopLookback == 0 || config_.atrStopBuffer < 0.0 ||
        config_.minimumRewardRisk <= 0.0 ||
        config_.longRsiMax <= 0.0 || config_.longRsiMax >= 50.0 ||
        config_.shortRsiMin <= 50.0 || config_.shortRsiMin >= 100.0) return signals;

    const auto& candles = m15.candles;
    const std::size_t warmup = std::max({config_.bandPeriod + 1,
                                         config_.rsiPeriod + 1,
                                         config_.atrPeriod + 1,
                                         config_.stopLookback + 1});
    if (candles.size() <= warmup) return signals;

    for (std::size_t i = warmup; i < candles.size(); ++i) {
        // Bands use only candles closed before the signal candle.
        const double priorMean = mean(candles, i - config_.bandPeriod, i);
        const double priorStd = deviation(candles, i - config_.bandPeriod, i, priorMean);
        const double currentMean = mean(candles, i - config_.bandPeriod + 1, i + 1);
        const double currentStd = deviation(candles, i - config_.bandPeriod + 1, i + 1, currentMean);
        const double priorLower = priorMean - config_.bandDeviation * priorStd;
        const double priorUpper = priorMean + config_.bandDeviation * priorStd;
        const double lower = currentMean - config_.bandDeviation * currentStd;
        const double upper = currentMean + config_.bandDeviation * currentStd;
        const double currentRsi = rsi(candles, i, config_.rsiPeriod);
        const double currentAtr = atr(candles, i, config_.atrPeriod);
        if (!std::isfinite(currentRsi) || !std::isfinite(currentAtr) ||
            currentAtr <= 0.0) continue;

        double swingLow = std::numeric_limits<double>::infinity();
        double swingHigh = -std::numeric_limits<double>::infinity();
        const std::size_t stopStart = i - config_.stopLookback + 1;
        for (std::size_t j = stopStart; j <= i; ++j) {
            swingLow = std::min(swingLow, candles[j].low);
            swingHigh = std::max(swingHigh, candles[j].high);
        }

        const auto& previous = candles[i - 1];
        const auto& current = candles[i];
        const bool lowerReentry = previous.close < priorLower && current.close > lower;
        const bool upperReentry = previous.close > priorUpper && current.close < upper;

        const bool bullishConfirmation = !config_.requireDirectionalCandleConfirmation ||
                                         current.close > current.open;
        const bool bearishConfirmation = !config_.requireDirectionalCandleConfirmation ||
                                         current.close < current.open;
        if (lowerReentry && bullishConfirmation && currentRsi <= config_.longRsiMax && current.close < currentMean) {
            const double stop = swingLow - config_.atrStopBuffer * currentAtr;
            const double risk = current.close - stop;
            const double reward = currentMean - current.close;
            if (risk > 0.0 && reward / risk >= config_.minimumRewardRisk) {
                auto& signal = signals[i];
                signal = {TradeSide::Long, stop, currentMean, true};
                signal.signalClose = current.close;
                signal.strategyAtr = currentAtr;
                signal.rsi = currentRsi;
                signal.bbLower = lower;
                signal.bbMiddle = currentMean;
                signal.bbUpper = upper;
                signal.previousLowerBand = priorLower;
                signal.previousUpperBand = priorUpper;
                signal.swingLow = swingLow;
                signal.swingHigh = swingHigh;
                signal.bandReentry = lowerReentry;
                signal.stopDistanceAtr = risk / currentAtr;
                signal.targetDistanceAtr = reward / currentAtr;
            }
        } else if (upperReentry && bearishConfirmation && currentRsi >= config_.shortRsiMin && current.close > currentMean) {
            const double stop = swingHigh + config_.atrStopBuffer * currentAtr;
            const double risk = stop - current.close;
            const double reward = current.close - currentMean;
            if (risk > 0.0 && reward / risk >= config_.minimumRewardRisk) {
                auto& signal = signals[i];
                signal = {TradeSide::Short, stop, currentMean, true};
                signal.signalClose = current.close;
                signal.strategyAtr = currentAtr;
                signal.rsi = currentRsi;
                signal.bbLower = lower;
                signal.bbMiddle = currentMean;
                signal.bbUpper = upper;
                signal.previousLowerBand = priorLower;
                signal.previousUpperBand = priorUpper;
                signal.swingLow = swingLow;
                signal.swingHigh = swingHigh;
                signal.bandReentry = upperReentry;
                signal.stopDistanceAtr = risk / currentAtr;
                signal.targetDistanceAtr = reward / currentAtr;
            }
        }
    }
    return signals;
}

} // namespace research
