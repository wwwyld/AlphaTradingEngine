#pragma once

#include "market/Candle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace research {

// Builds UTC daily candles from a continuous 1m tape. Partial first/last UTC
// days are ignored; any missing/duplicate minute inside the supplied tape is
// rejected so a malformed day can never masquerade as a completed D1 bar.
class DailyCandleAggregator {
public:
    static constexpr std::int64_t MinuteMs = 60LL * 1000LL;
    static constexpr std::int64_t DayMs = 24LL * 60LL * MinuteMs;
    static constexpr std::int64_t MinuteCloseOffsetMs = MinuteMs - 1;

    static bool buildUtcDaily(const market::KlineSeries& minuteBars,
                              market::KlineSeries& dailyBars,
                              std::string* error = nullptr) {
        const auto fail = [&](const char* message) {
            if (error) *error = message;
            dailyBars = {};
            return false;
        };
        if (!minuteBars.isValid() || minuteBars.interval != "1m")
            return fail("daily_aggregation_requires_valid_1m_series");

        for (std::size_t i = 0; i < minuteBars.candles.size(); ++i) {
            const auto& candle = minuteBars.candles[i];
            if (candle.openTimeMs % MinuteMs != 0 ||
                candle.closeTimeMs != candle.openTimeMs + MinuteCloseOffsetMs)
                return fail("minute_candle_timestamp_alignment_invalid");
            if (i > 0 && candle.openTimeMs !=
                    minuteBars.candles[i - 1].openTimeMs + MinuteMs)
                return fail("minute_tape_has_gap_or_duplicate");
        }

        market::KlineSeries result;
        result.symbol = minuteBars.symbol;
        result.interval = "1d";
        const auto& bars = minuteBars.candles;
        std::size_t begin = 0;
        while (begin < bars.size()) {
            const std::int64_t dayStart =
                (bars[begin].openTimeMs / DayMs) * DayMs;
            const std::int64_t nextDay = dayStart + DayMs;
            std::size_t end = begin;
            while (end < bars.size() && bars[end].openTimeMs < nextDay) ++end;

            const std::size_t count = end - begin;
            const bool complete = count == 1440 &&
                bars[begin].openTimeMs == dayStart &&
                bars[end - 1].openTimeMs == nextDay - MinuteMs;
            if (complete) {
                market::Candle daily;
                daily.openTimeMs = dayStart;
                daily.closeTimeMs = nextDay - 1;
                daily.open = bars[begin].open;
                daily.high = bars[begin].high;
                daily.low = bars[begin].low;
                daily.close = bars[end - 1].close;
                daily.volume = 0.0;
                for (std::size_t i = begin; i < end; ++i) {
                    if (bars[i].openTimeMs != dayStart +
                            static_cast<std::int64_t>(i - begin) * MinuteMs)
                        return fail("daily_bucket_is_not_contiguous");
                    if (i > begin) {
                        daily.high = std::max(daily.high, bars[i].high);
                        daily.low = std::min(daily.low, bars[i].low);
                    }
                    daily.volume += bars[i].volume;
                }
                result.candles.push_back(daily);
            } else {
                const bool edgeBucket = begin == 0 || end == bars.size();
                if (!edgeBucket)
                    return fail("incomplete_interior_utc_day");
            }
            begin = end;
        }

        if (result.candles.empty())
            return fail("no_complete_utc_daily_candles");
        if (!result.isValid())
            return fail("aggregated_daily_series_invalid");
        dailyBars = std::move(result);
        if (error) error->clear();
        return true;
    }
};

} // namespace research
