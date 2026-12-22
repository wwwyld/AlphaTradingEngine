#include "research/TrendPullbackBreakoutStrategy.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace research {
namespace {
std::vector<double> ema(const std::vector<market::Candle>& candles, std::size_t period) {
    std::vector<double> values(candles.size(), std::numeric_limits<double>::quiet_NaN());
    if (period == 0 || candles.size() < period) return values;
    const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
    double seed = 0.0;
    for (std::size_t i = 0; i < period; ++i) seed += candles[i].close;
    values[period - 1] = seed / static_cast<double>(period);
    for (std::size_t i = period; i < candles.size(); ++i)
        values[i] = alpha * candles[i].close + (1.0 - alpha) * values[i - 1];
    return values;
}
std::vector<double> atr(const std::vector<market::Candle>& candles, std::size_t period) {
    std::vector<double> values(candles.size(), std::numeric_limits<double>::quiet_NaN());
    if (period == 0 || candles.size() <= period) return values;
    std::vector<double> tr(candles.size(), 0.0);
    for (std::size_t i = 1; i < candles.size(); ++i) {
        tr[i] = std::max({candles[i].high - candles[i].low,
            std::abs(candles[i].high - candles[i-1].close),
            std::abs(candles[i].low - candles[i-1].close)});
    }
    double sum = 0.0;
    for (std::size_t i = 1; i <= period; ++i) sum += tr[i];
    values[period] = sum / static_cast<double>(period);
    for (std::size_t i = period + 1; i < candles.size(); ++i)
        values[i] = (values[i-1] * static_cast<double>(period - 1) + tr[i]) /
                    static_cast<double>(period);
    return values;
}
}

TrendPullbackBreakoutStrategy::TrendPullbackBreakoutStrategy(TrendPullbackBreakoutConfig config)
    : config_(config) {}

std::vector<BacktestSignal> TrendPullbackBreakoutStrategy::generate(
    const market::KlineSeries& m15, const market::KlineSeries& h1,
    const market::KlineSeries& h4) const {
    std::vector<BacktestSignal> signals(m15.candles.size());
    if (!m15.isValid() || !h1.isValid() || !h4.isValid() ||
        m15.symbol != h1.symbol || m15.symbol != h4.symbol ||
        config_.trendFastEma == 0 || config_.trendSlowEma <= config_.trendFastEma ||
        config_.pullbackEma == 0 || config_.atrPeriod == 0 ||
        config_.pullbackLookback == 0 || config_.breakoutLookback == 0 ||
        config_.breakoutRetestMaxWaitBars == 0 ||
        config_.breakoutRetestToleranceAtr < 0.0 ||
        config_.breakoutRetestMaxPenetrationAtr <= 0.0 ||
        config_.atrStopMultiplier <= 0.0 || config_.rewardRisk <= 0.0 ||
        config_.minAtrPercent < 0.0) return signals;

    const auto h1Fast = ema(h1.candles, config_.trendFastEma);
    const auto h1Slow = ema(h1.candles, config_.trendSlowEma);
    const auto h4Fast = ema(h4.candles, config_.trendFastEma);
    const auto h4Slow = ema(h4.candles, config_.trendSlowEma);
    const auto m15Ema = ema(m15.candles, config_.pullbackEma);
    const auto m15Atr = atr(m15.candles, config_.atrPeriod);
    std::size_t p1 = 0, p4 = 0;
    bool pendingLongRetest = false, pendingShortRetest = false;
    double pendingLongLevel = 0.0, pendingShortLevel = 0.0;
    std::size_t pendingLongExpiry = 0, pendingShortExpiry = 0;

    for (std::size_t i = 0; i < m15.candles.size(); ++i) {
        const auto& bar = m15.candles[i];
        while (p1 + 1 < h1.candles.size() && h1.candles[p1 + 1].closeTimeMs <= bar.closeTimeMs) ++p1;
        while (p4 + 1 < h4.candles.size() && h4.candles[p4 + 1].closeTimeMs <= bar.closeTimeMs) ++p4;
        if (h1.candles[p1].closeTimeMs > bar.closeTimeMs ||
            h4.candles[p4].closeTimeMs > bar.closeTimeMs ||
            !std::isfinite(h1Fast[p1]) || !std::isfinite(h1Slow[p1]) ||
            !std::isfinite(h4Fast[p4]) || !std::isfinite(h4Slow[p4]) ||
            !std::isfinite(m15Ema[i]) || !std::isfinite(m15Atr[i]) ||
            i < config_.breakoutLookback || i < config_.pullbackLookback) continue;
        if (m15Atr[i] / bar.close < config_.minAtrPercent) continue;

        double priorHigh = -std::numeric_limits<double>::infinity();
        double priorLow = std::numeric_limits<double>::infinity();
        for (std::size_t j = i - config_.breakoutLookback; j < i; ++j) {
            priorHigh = std::max(priorHigh, m15.candles[j].high);
            priorLow = std::min(priorLow, m15.candles[j].low);
        }
        bool recentLongPullback = false, recentShortPullback = false;
        double swingLow = std::numeric_limits<double>::infinity();
        double swingHigh = -std::numeric_limits<double>::infinity();
        for (std::size_t j = i - config_.pullbackLookback; j < i; ++j) {
            recentLongPullback = recentLongPullback ||
                (m15.candles[j].low <= m15Ema[j] && m15.candles[j].close >= m15Ema[j]);
            recentShortPullback = recentShortPullback ||
                (m15.candles[j].high >= m15Ema[j] && m15.candles[j].close <= m15Ema[j]);
            swingLow = std::min(swingLow, m15.candles[j].low);
            swingHigh = std::max(swingHigh, m15.candles[j].high);
        }
        const bool bullish = h1Fast[p1] > h1Slow[p1] && h4Fast[p4] > h4Slow[p4];
        const bool bearish = h1Fast[p1] < h1Slow[p1] && h4Fast[p4] < h4Slow[p4];

        if (config_.entryMode == TrendEntryMode::BreakoutRetestOnly) {
            if (!bullish) pendingLongRetest = false;
            if (!bearish) pendingShortRetest = false;
            const double retestTolerance =
                config_.breakoutRetestToleranceAtr * m15Atr[i];
            const double maxPenetration =
                config_.breakoutRetestMaxPenetrationAtr * m15Atr[i];

            if (pendingLongRetest) {
                if (i > pendingLongExpiry ||
                    bar.close < pendingLongLevel - maxPenetration) {
                    pendingLongRetest = false;
                } else if (i > 0 &&
                           bar.low <= pendingLongLevel + retestTolerance &&
                           bar.low >= pendingLongLevel - maxPenetration &&
                           bar.close > pendingLongLevel) {
                    const double stop = std::min({swingLow, bar.low,
                        bar.close - config_.atrStopMultiplier * m15Atr[i]});
                    const double risk = bar.close - stop;
                    pendingLongRetest = false;
                    if (risk > 0.0) {
                        auto& signal = signals[i];
                        signal = {TradeSide::Long, stop,
                            bar.close + config_.rewardRisk * risk, true};
                        signal.signalClose = bar.close;
                        signal.strategyAtr = m15Atr[i];
                        signal.trendEma = m15Ema[i];
                        signal.h1FastEma = h1Fast[p1];
                        signal.h1SlowEma = h1Slow[p1];
                        signal.h4FastEma = h4Fast[p4];
                        signal.h4SlowEma = h4Slow[p4];
                        signal.priorHigh = pendingLongLevel;
                        signal.priorLow = priorLow;
                        signal.swingLow = std::min(swingLow, bar.low);
                        signal.swingHigh = swingHigh;
                        signal.pullbackDetected = true;
                        signal.breakoutConfirmed = true;
                        signal.breakoutDistanceAtr =
                            (bar.close - pendingLongLevel) / m15Atr[i];
                        signal.stopDistanceAtr = risk / m15Atr[i];
                        signal.targetDistanceAtr =
                            (signal.targetPrice - bar.close) / m15Atr[i];
                    }
                    continue;
                }
            }

            if (pendingShortRetest) {
                if (i > pendingShortExpiry ||
                    bar.close > pendingShortLevel + maxPenetration) {
                    pendingShortRetest = false;
                } else if (i > 0 &&
                           bar.high >= pendingShortLevel - retestTolerance &&
                           bar.high <= pendingShortLevel + maxPenetration &&
                           bar.close < pendingShortLevel) {
                    const double stop = std::max({swingHigh, bar.high,
                        bar.close + config_.atrStopMultiplier * m15Atr[i]});
                    const double risk = stop - bar.close;
                    pendingShortRetest = false;
                    if (risk > 0.0) {
                        auto& signal = signals[i];
                        signal = {TradeSide::Short, stop,
                            bar.close - config_.rewardRisk * risk, true};
                        signal.signalClose = bar.close;
                        signal.strategyAtr = m15Atr[i];
                        signal.trendEma = m15Ema[i];
                        signal.h1FastEma = h1Fast[p1];
                        signal.h1SlowEma = h1Slow[p1];
                        signal.h4FastEma = h4Fast[p4];
                        signal.h4SlowEma = h4Slow[p4];
                        signal.priorHigh = priorHigh;
                        signal.priorLow = pendingShortLevel;
                        signal.swingLow = swingLow;
                        signal.swingHigh = std::max(swingHigh, bar.high);
                        signal.pullbackDetected = true;
                        signal.breakoutConfirmed = true;
                        signal.breakoutDistanceAtr =
                            (pendingShortLevel - bar.close) / m15Atr[i];
                        signal.stopDistanceAtr = risk / m15Atr[i];
                        signal.targetDistanceAtr =
                            (bar.close - signal.targetPrice) / m15Atr[i];
                    }
                    continue;
                }
            }

            // Confirm breakout on this closed 15m bar; never enter on the
            // confirmation candle. Wait for a later retest/reclaim instead.
            if (!pendingLongRetest && bullish && bar.close > priorHigh) {
                pendingLongRetest = true;
                pendingLongLevel = priorHigh;
                pendingLongExpiry = i + std::min(
                    config_.breakoutRetestMaxWaitBars,
                    m15.candles.size() - 1 - i);
            }
            if (!pendingShortRetest && bearish && bar.close < priorLow) {
                pendingShortRetest = true;
                pendingShortLevel = priorLow;
                pendingShortExpiry = i + std::min(
                    config_.breakoutRetestMaxWaitBars,
                    m15.candles.size() - 1 - i);
            }
            continue;
        }

        const bool useBreakout = config_.entryMode == TrendEntryMode::BreakoutOnly;
        const bool usePullback = config_.entryMode == TrendEntryMode::PullbackOnly;
        const bool longSetup = useBreakout ? bar.close > priorHigh
            : usePullback ? (recentLongPullback && bar.close > m15Ema[i])
                          : (recentLongPullback && bar.close > priorHigh);
        const bool shortSetup = useBreakout ? bar.close < priorLow
            : usePullback ? (recentShortPullback && bar.close < m15Ema[i])
                          : (recentShortPullback && bar.close < priorLow);
        if (bullish && longSetup) {
            const double stop = std::min(swingLow, bar.close - config_.atrStopMultiplier * m15Atr[i]);
            const double risk = bar.close - stop;
            if (risk > 0.0) {
                auto& signal = signals[i];
                signal = {TradeSide::Long, stop, bar.close + config_.rewardRisk * risk, true};
                signal.signalClose = bar.close;
                signal.strategyAtr = m15Atr[i];
                signal.trendEma = m15Ema[i];
                signal.h1FastEma = h1Fast[p1];
                signal.h1SlowEma = h1Slow[p1];
                signal.h4FastEma = h4Fast[p4];
                signal.h4SlowEma = h4Slow[p4];
                signal.priorHigh = priorHigh;
                signal.priorLow = priorLow;
                signal.swingLow = swingLow;
                signal.swingHigh = swingHigh;
                signal.pullbackDetected = recentLongPullback;
                signal.breakoutConfirmed = bar.close > priorHigh;
                signal.breakoutDistanceAtr = (bar.close - priorHigh) / m15Atr[i];
                signal.stopDistanceAtr = risk / m15Atr[i];
                signal.targetDistanceAtr = (signal.targetPrice - bar.close) / m15Atr[i];
            }
        } else if (bearish && shortSetup) {
            const double stop = std::max(swingHigh, bar.close + config_.atrStopMultiplier * m15Atr[i]);
            const double risk = stop - bar.close;
            if (risk > 0.0) {
                auto& signal = signals[i];
                signal = {TradeSide::Short, stop, bar.close - config_.rewardRisk * risk, true};
                signal.signalClose = bar.close;
                signal.strategyAtr = m15Atr[i];
                signal.trendEma = m15Ema[i];
                signal.h1FastEma = h1Fast[p1];
                signal.h1SlowEma = h1Slow[p1];
                signal.h4FastEma = h4Fast[p4];
                signal.h4SlowEma = h4Slow[p4];
                signal.priorHigh = priorHigh;
                signal.priorLow = priorLow;
                signal.swingLow = swingLow;
                signal.swingHigh = swingHigh;
                signal.pullbackDetected = recentShortPullback;
                signal.breakoutConfirmed = bar.close < priorLow;
                signal.breakoutDistanceAtr = (priorLow - bar.close) / m15Atr[i];
                signal.stopDistanceAtr = risk / m15Atr[i];
                signal.targetDistanceAtr = (bar.close - signal.targetPrice) / m15Atr[i];
            }
        }
    }
    return signals;
}

} // namespace research
