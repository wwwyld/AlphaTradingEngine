#pragma once

#include "market/RegimeClassifier.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace market {

struct CalendarRegimeClassifierConfig {
    // Baseline parameters are deliberately timeframe-specific. They are
    // starting values for walk-forward research, not optimized parameters.
    // Candidate thresholds are horizon-specific and intentionally remain
    // fixed for this exploratory baseline. They must be selected on training
    // windows and frozen before each out-of-sample fold.
    RegimeClassifierConfig monthly{2, 4, 8, 3, 4, 0.025, 0.020, 0.55};
    RegimeClassifierConfig weekly{3, 6, 12, 5, 8, 0.012, 0.010, 0.40};
    RegimeClassifierConfig daily{5, 10, 20, 10, 20, 0.004, 0.003, 0.25};
    double monthlyWeight = 0.45;
    double weeklyWeight = 0.35;
    double dailyWeight = 0.20;
};

struct CalendarRegimeDecision {
    std::size_t monthlyIndex = std::numeric_limits<std::size_t>::max();
    std::size_t weeklyIndex = std::numeric_limits<std::size_t>::max();
    std::size_t dailyIndex = std::numeric_limits<std::size_t>::max();
    RegimeFeatures monthlyFeatures;
    RegimeFeatures weeklyFeatures;
    RegimeFeatures dailyFeatures;
    RegimeScores monthlyScores;
    RegimeScores weeklyScores;
    RegimeScores dailyScores;
    RegimeScores combinedScores;
    bool valid = false;
};

// Builds one decision snapshot per daily close. Monthly and weekly inputs are
// selected only when their close time is <= the daily close time. The resulting
// daily signal must still be executed on a later 1m open by the execution layer.
class CalendarRegimeClassifier {
public:
    explicit CalendarRegimeClassifier(CalendarRegimeClassifierConfig config = {})
        : config_(config), monthly_(config.monthly), weekly_(config.weekly),
          daily_(config.daily) {}

    bool build(const KlineSeries& monthly, const KlineSeries& weekly,
               const KlineSeries& daily,
               std::vector<CalendarRegimeDecision>& out,
               std::string* error = nullptr) const {
        out.clear();
        const auto fail = [&](const char* message) {
            if (error) *error = message;
            out.clear();
            return false;
        };
        if (!monthly.isValid() || !weekly.isValid() || !daily.isValid() ||
            monthly.interval != "1M" || weekly.interval != "1w" ||
            daily.interval != "1d" || monthly.symbol != weekly.symbol ||
            monthly.symbol != daily.symbol ||
            !strictCloseOrder(monthly) || !strictCloseOrder(weekly) ||
            !strictCloseOrder(daily))
            return fail("invalid_or_mismatched_calendar_regime_series");
        if (!validConfig())
            return fail("invalid_calendar_regime_classifier_config");

        const auto monthlyCache = monthly_.prepare(monthly);
        const auto weeklyCache = weekly_.prepare(weekly);
        const auto dailyCache = daily_.prepare(daily);
        out.resize(daily.candles.size());
        std::size_t monthlyCursor = 0;
        std::size_t weeklyCursor = 0;

        for (std::size_t i = 0; i < daily.candles.size(); ++i) {
            const auto decisionTime = daily.candles[i].closeTimeMs;
            while (monthlyCursor < monthly.candles.size() &&
                   monthly.candles[monthlyCursor].closeTimeMs <= decisionTime)
                ++monthlyCursor;
            while (weeklyCursor < weekly.candles.size() &&
                   weekly.candles[weeklyCursor].closeTimeMs <= decisionTime)
                ++weeklyCursor;

            auto& decision = out[i];
            decision.dailyIndex = i;
            if (monthlyCursor == 0 || weeklyCursor == 0) continue;
            decision.monthlyIndex = monthlyCursor - 1;
            decision.weeklyIndex = weeklyCursor - 1;
            decision.monthlyFeatures = monthly_.extractAt(
                monthly, decision.monthlyIndex, &monthlyCache);
            decision.weeklyFeatures = weekly_.extractAt(
                weekly, decision.weeklyIndex, &weeklyCache);
            decision.dailyFeatures = daily_.extractAt(daily, i, &dailyCache);
            if (!decision.monthlyFeatures.valid || !decision.weeklyFeatures.valid ||
                !decision.dailyFeatures.valid) continue;

            decision.monthlyScores = monthly_.score(decision.monthlyFeatures);
            decision.weeklyScores = weekly_.score(decision.weeklyFeatures);
            decision.dailyScores = daily_.score(decision.dailyFeatures);
            for (std::size_t k = 0; k < decision.combinedScores.values.size(); ++k) {
                decision.combinedScores.values[k] =
                    (config_.monthlyWeight * decision.monthlyScores.values[k] +
                     config_.weeklyWeight * decision.weeklyScores.values[k] +
                     config_.dailyWeight * decision.dailyScores.values[k]) /
                    (config_.monthlyWeight + config_.weeklyWeight + config_.dailyWeight);
            }
            decision.valid = true;
        }
        if (error) error->clear();
        return true;
    }

private:
    static bool strictCloseOrder(const KlineSeries& series) {
        for (std::size_t i = 1; i < series.candles.size(); ++i)
            if (series.candles[i].closeTimeMs <= series.candles[i - 1].closeTimeMs)
                return false;
        return true;
    }

    static bool validTimeframeConfig(const RegimeClassifierConfig& timeframe) {
        return timeframe.fastPeriod > 0 &&
               timeframe.slowPeriod > timeframe.fastPeriod &&
               timeframe.longPeriod > timeframe.slowPeriod &&
               timeframe.atrPeriod > 0 && timeframe.structureLookback >= 2 &&
               std::isfinite(timeframe.trendSlopeThreshold) &&
               timeframe.trendSlopeThreshold > 0.0 &&
               std::isfinite(timeframe.trendSeparationThreshold) &&
               timeframe.trendSeparationThreshold > 0.0 &&
               std::isfinite(timeframe.rangeEfficiencyMax) &&
               timeframe.rangeEfficiencyMax > 0.0;
    }

    bool validConfig() const {
        const double total = config_.monthlyWeight + config_.weeklyWeight +
                             config_.dailyWeight;
        return validTimeframeConfig(config_.monthly) &&
               validTimeframeConfig(config_.weekly) &&
               validTimeframeConfig(config_.daily) &&
               std::isfinite(config_.monthlyWeight) && config_.monthlyWeight > 0.0 &&
               std::isfinite(config_.weeklyWeight) && config_.weeklyWeight > 0.0 &&
               std::isfinite(config_.dailyWeight) && config_.dailyWeight > 0.0 &&
               std::isfinite(total) && total > 0.0;
    }

    CalendarRegimeClassifierConfig config_;
    RegimeClassifier monthly_;
    RegimeClassifier weekly_;
    RegimeClassifier daily_;
};

} // namespace market
