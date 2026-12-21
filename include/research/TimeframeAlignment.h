#pragma once

#include "market/Candle.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace research {

struct ClosedTimeframeIndices {
    static constexpr std::size_t unavailable = std::numeric_limits<std::size_t>::max();
    std::size_t monthly = unavailable;
    std::size_t weekly = unavailable;
    std::size_t daily = unavailable;
};

// Returns the newest candle whose close timestamp is strictly earlier than
// decisionTimeMs. Equality is deliberately excluded: a candle closing at the
// execution bar's open is not considered available before that open.
inline bool hasStrictlyIncreasingCloseTimes(const market::KlineSeries& series) {
    std::int64_t previousClose = -1;
    for (const auto& candle : series.candles) {
        if (candle.closeTimeMs <= previousClose) return false;
        previousClose = candle.closeTimeMs;
    }
    return true;
}

inline std::size_t latestStrictlyClosedIndex(
    const market::KlineSeries& series, std::int64_t decisionTimeMs) {
    if (!series.isValid() || !hasStrictlyIncreasingCloseTimes(series) ||
        decisionTimeMs <= 0)
        return ClosedTimeframeIndices::unavailable;
    const auto it = std::lower_bound(
        series.candles.begin(), series.candles.end(), decisionTimeMs,
        [](const market::Candle& candle, std::int64_t time) {
            return candle.closeTimeMs < time;
        });
    if (it == series.candles.begin())
        return ClosedTimeframeIndices::unavailable;
    return static_cast<std::size_t>(std::distance(series.candles.begin(), it) - 1);
}

inline bool buildMonthlyWeeklyDailyAlignment(
    const market::KlineSeries& monthly,
    const market::KlineSeries& weekly,
    const market::KlineSeries& daily,
    const market::KlineSeries& execution1m,
    std::vector<ClosedTimeframeIndices>& out,
    std::string* error = nullptr) {
    out.clear();
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        out.clear();
        return false;
    };
    if (!monthly.isValid() || !weekly.isValid() || !daily.isValid() ||
        !execution1m.isValid() || monthly.interval != "1M" ||
        weekly.interval != "1w" || daily.interval != "1d" ||
        execution1m.interval != "1m" ||
        !hasStrictlyIncreasingCloseTimes(monthly) ||
        !hasStrictlyIncreasingCloseTimes(weekly) ||
        !hasStrictlyIncreasingCloseTimes(daily) ||
        !hasStrictlyIncreasingCloseTimes(execution1m) ||
        monthly.symbol != weekly.symbol || monthly.symbol != daily.symbol ||
        monthly.symbol != execution1m.symbol)
        return fail("invalid_or_mismatched_month_week_day_alignment_input");

    out.reserve(execution1m.candles.size());
    for (const auto& execution : execution1m.candles) {
        ClosedTimeframeIndices indices;
        indices.monthly = latestStrictlyClosedIndex(monthly, execution.openTimeMs);
        indices.weekly = latestStrictlyClosedIndex(weekly, execution.openTimeMs);
        indices.daily = latestStrictlyClosedIndex(daily, execution.openTimeMs);
        out.push_back(indices);
    }
    if (error) error->clear();
    return true;
}

} // namespace research
