#pragma once

#include "market/CalendarRegimeClassifier.h"
#include "research/PortfolioBacktestEngine.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace research {

struct CalendarTrendPullbackConfig {
    std::size_t fastEmaPeriod = 5;
    std::size_t pullbackEmaPeriod = 10;
    std::size_t atrPeriod = 14;
    std::size_t swingLookback = 10;
    double atrStopMultiplier = 1.5;
    double rewardRisk = 2.5;
    double minimumAtrPercent = 0.001;
    double pullbackToleranceAtr = 0.25;
};

class CalendarTrendPullbackStrategy {
public:
    explicit CalendarTrendPullbackStrategy(CalendarTrendPullbackConfig config = {})
        : config_(config) {}

    std::vector<BacktestSignal> generate(
        const market::KlineSeries& daily,
        const std::vector<market::CalendarRegimeDecision>& decisions) const {
        std::vector<BacktestSignal> signals(daily.candles.size());
        if (!daily.isValid() || daily.interval != "1d" ||
            decisions.size() != daily.candles.size() ||
            config_.fastEmaPeriod == 0 ||
            config_.pullbackEmaPeriod <= config_.fastEmaPeriod ||
            config_.atrPeriod == 0 || config_.swingLookback < 2 ||
            !finitePositive(config_.atrStopMultiplier) ||
            !finitePositive(config_.rewardRisk) ||
            !std::isfinite(config_.minimumAtrPercent) ||
            config_.minimumAtrPercent < 0.0 ||
            !std::isfinite(config_.pullbackToleranceAtr) ||
            config_.pullbackToleranceAtr < 0.0) return {};

        const auto fast = ema(daily, config_.fastEmaPeriod);
        const auto pullback = ema(daily, config_.pullbackEmaPeriod);
        const auto volatility = atr(daily, config_.atrPeriod);
        for (std::size_t i = 1; i < daily.candles.size(); ++i) {
            const auto& bar = daily.candles[i];
            const auto& decision = decisions[i];
            if (!decision.valid || decision.dailyIndex != i ||
                !std::isfinite(fast[i]) || !std::isfinite(pullback[i]) ||
                !std::isfinite(volatility[i]) || volatility[i] <= 0.0 ||
                volatility[i] / bar.close < config_.minimumAtrPercent ||
                i < config_.swingLookback) continue;

            const auto regime = decision.combinedScores.strongest();
            const double tolerance = config_.pullbackToleranceAtr * volatility[i];
            double swingLow = std::numeric_limits<double>::infinity();
            double swingHigh = -std::numeric_limits<double>::infinity();
            bool longPullback = false;
            bool shortPullback = false;
            for (std::size_t j = i - config_.swingLookback; j < i; ++j) {
                const auto& prior = daily.candles[j];
                swingLow = std::min(swingLow, prior.low);
                swingHigh = std::max(swingHigh, prior.high);
                longPullback = longPullback ||
                    (prior.low <= pullback[j] + tolerance &&
                     prior.close >= pullback[j]);
                shortPullback = shortPullback ||
                    (prior.high >= pullback[j] - tolerance &&
                     prior.close <= pullback[j]);
            }

            if (regime == market::Regime::Uptrend && fast[i] > pullback[i] &&
                longPullback && bar.close > fast[i]) {
                const double stop = std::min(swingLow,
                    bar.close - config_.atrStopMultiplier * volatility[i]);
                const double risk = bar.close - stop;
                const double target = bar.close + config_.rewardRisk * risk;
                if (finitePositive(bar.close) && finitePositive(stop) &&
                    finitePositive(risk) && finitePositive(target) &&
                    target > bar.close) {
                    auto& signal = signals[i];
                    signal = {TradeSide::Long, stop, target, true};
                    populateDiagnostics(signal, bar.close, volatility[i],
                        pullback[i], fast[i], swingLow, swingHigh, true);
                }
            } else if (regime == market::Regime::Downtrend &&
                       fast[i] < pullback[i] && shortPullback &&
                       bar.close < fast[i]) {
                const double stop = std::max(swingHigh,
                    bar.close + config_.atrStopMultiplier * volatility[i]);
                const double risk = stop - bar.close;
                const double target = bar.close - config_.rewardRisk * risk;
                if (finitePositive(bar.close) && finitePositive(stop) &&
                    finitePositive(risk) && finitePositive(target) &&
                    target < bar.close) {
                    auto& signal = signals[i];
                    signal = {TradeSide::Short, stop, target, true};
                    populateDiagnostics(signal, bar.close, volatility[i],
                        pullback[i], fast[i], swingLow, swingHigh, false);
                }
            }
        }
        return signals;
    }

private:
    static bool finitePositive(double value) {
        return std::isfinite(value) && value > 0.0;
    }

    static std::vector<double> ema(const market::KlineSeries& series,
                                   std::size_t period) {
        std::vector<double> values(series.candles.size(),
            std::numeric_limits<double>::quiet_NaN());
        if (period == 0 || series.candles.size() < period) return values;
        const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
        double seed = 0.0;
        for (std::size_t i = 0; i < period; ++i) seed += series.candles[i].close;
        values[period - 1] = seed / static_cast<double>(period);
        for (std::size_t i = period; i < series.candles.size(); ++i)
            values[i] = alpha * series.candles[i].close +
                (1.0 - alpha) * values[i - 1];
        return values;
    }

    static std::vector<double> atr(const market::KlineSeries& series,
                                   std::size_t period) {
        std::vector<double> values(series.candles.size(),
            std::numeric_limits<double>::quiet_NaN());
        if (period == 0 || series.candles.size() <= period) return values;
        double sum = 0.0;
        for (std::size_t i = 1; i <= period; ++i) {
            const auto& current = series.candles[i];
            const auto& previous = series.candles[i - 1];
            sum += std::max({current.high - current.low,
                std::abs(current.high - previous.close),
                std::abs(current.low - previous.close)});
        }
        values[period] = sum / static_cast<double>(period);
        for (std::size_t i = period + 1; i < series.candles.size(); ++i) {
            const auto& current = series.candles[i];
            const auto& previous = series.candles[i - 1];
            const double tr = std::max({current.high - current.low,
                std::abs(current.high - previous.close),
                std::abs(current.low - previous.close)});
            values[i] = (values[i - 1] * static_cast<double>(period - 1) + tr) /
                static_cast<double>(period);
        }
        return values;
    }

    static void populateDiagnostics(BacktestSignal& signal, double close,
        double atrValue, double pullbackEma, double fastEma,
        double swingLow, double swingHigh, bool isLong) {
        signal.signalClose = close;
        signal.strategyAtr = atrValue;
        signal.trendEma = pullbackEma;
        signal.h1FastEma = fastEma;
        signal.h1SlowEma = pullbackEma;
        signal.priorHigh = swingHigh;
        signal.priorLow = swingLow;
        signal.swingLow = swingLow;
        signal.swingHigh = swingHigh;
        signal.pullbackDetected = true;
        signal.breakoutConfirmed = false;
        const double risk = isLong ? close - signal.stopPrice
                                   : signal.stopPrice - close;
        const double reward = isLong ? signal.targetPrice - close
                                     : close - signal.targetPrice;
        signal.stopDistanceAtr = risk / atrValue;
        signal.targetDistanceAtr = reward / atrValue;
    }

    CalendarTrendPullbackConfig config_;
};

} // namespace research
