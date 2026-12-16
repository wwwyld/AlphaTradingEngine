#pragma once

#include "market/Candle.h"
#include "market/MarketRegime.h"

#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace research {

struct RangeGridExecutionContext {
    static constexpr std::size_t unavailableIndex =
        std::numeric_limits<std::size_t>::max();

    std::size_t closedM15Index = unavailableIndex;
    std::size_t closedH1Index = unavailableIndex;
    market::Regime regime = market::Regime::Unknown;
    bool rangeActive = false;
};

// Maps each 1m execution bar to the latest fully closed 15m and 1h bars.
// A decision is actionable only when source.closeTimeMs < execution.openTimeMs.
// This strict inequality prevents a just-closed signal candle from being
// traded inside its own interval.
inline bool buildRangeGridExecutionTimeline(
    const market::KlineSeries& minuteBars,
    const market::KlineSeries& m15,
    const market::KlineSeries& h1,
    const std::vector<market::Regime>& m15Regimes,
    std::vector<RangeGridExecutionContext>& out,
    std::string* error = nullptr) {
    out.clear();
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!minuteBars.isValid() || !m15.isValid() || !h1.isValid() ||
        minuteBars.interval != "1m" || m15.interval != "15m" ||
        h1.interval != "1h" || minuteBars.symbol != m15.symbol ||
        minuteBars.symbol != h1.symbol || m15Regimes.size() != m15.candles.size())
        return fail("invalid_or_mismatched_execution_timeline_input");

    out.reserve(minuteBars.candles.size());
    std::size_t m15Cursor = 0;
    std::size_t h1Cursor = 0;
    for (const auto& minute : minuteBars.candles) {
        while (m15Cursor < m15.candles.size() &&
               m15.candles[m15Cursor].closeTimeMs < minute.openTimeMs)
            ++m15Cursor;
        while (h1Cursor < h1.candles.size() &&
               h1.candles[h1Cursor].closeTimeMs < minute.openTimeMs)
            ++h1Cursor;

        RangeGridExecutionContext context;
        if (m15Cursor > 0) {
            context.closedM15Index = m15Cursor - 1;
            context.regime = m15Regimes[context.closedM15Index];
            context.rangeActive = context.regime == market::Regime::Range;
        }
        if (h1Cursor > 0) context.closedH1Index = h1Cursor - 1;
        out.push_back(context);
    }
    if (error) error->clear();
    return true;
}

} // namespace research
