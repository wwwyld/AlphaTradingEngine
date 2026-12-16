#pragma once

#include "market/Candle.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace market {

enum class UtcCalendarInterval { Day, Week, Month, Quarter, Year };

struct AggregationResult {
    bool ok = false;
    std::string error;
    KlineSeries series;
};

// Calendar aggregation from contiguous UTC 1-minute candles. Partial edge
// buckets are omitted; any gap, duplicate, or out-of-order minute is rejected.
class UtcTimeframeAggregator {
public:
    static AggregationResult aggregate(const KlineSeries& source,
                                       UtcCalendarInterval interval) {
        AggregationResult result;
        if (source.symbol.empty() || source.interval != "1m" || source.candles.empty()) {
            result.error = "source must be a non-empty 1m series with a symbol";
            return result;
        }
        for (std::size_t i = 0; i < source.candles.size(); ++i) {
            const auto& c = source.candles[i];
            if (c.openTimeMs < 0 || c.openTimeMs % kMinuteMs != 0 ||
                c.closeTimeMs != c.openTimeMs + kMinuteMs - 1 ||
                !validCandle(c)) {
                result.error = "invalid or non-minute-aligned source candle";
                return result;
            }
            if (i && c.openTimeMs != source.candles[i - 1].openTimeMs + kMinuteMs) {
                result.error = "source minutes contain a gap, duplicate, or disorder";
                return result;
            }
        }

        result.series.symbol = source.symbol;
        result.series.interval = intervalName(interval);
        std::size_t i = 0;
        while (i < source.candles.size()) {
            const std::int64_t start = bucketStart(source.candles[i].openTimeMs, interval);
            const std::int64_t end = nextBucketStart(start, interval);
            const std::int64_t expected = (end - start) / kMinuteMs;
            std::size_t j = i;
            while (j < source.candles.size() && source.candles[j].openTimeMs < end) ++j;

            // Only emit a calendar candle when every minute in the bucket exists.
            if (source.candles[i].openTimeMs == start &&
                static_cast<std::int64_t>(j - i) == expected &&
                source.candles[j - 1].openTimeMs == end - kMinuteMs) {
                Candle out;
                out.openTimeMs = start;
                out.closeTimeMs = end - 1;
                out.open = source.candles[i].open;
                out.high = source.candles[i].high;
                out.low = source.candles[i].low;
                out.close = source.candles[j - 1].close;
                out.volume = 0.0;
                for (std::size_t k = i; k < j; ++k) {
                    if (source.candles[k].high > out.high) out.high = source.candles[k].high;
                    if (source.candles[k].low < out.low) out.low = source.candles[k].low;
                    out.volume += source.candles[k].volume;
                }
                result.series.candles.push_back(out);
            }
            i = j;
        }
        result.ok = true;
        return result;
    }

    // The close timestamp is inclusive (end-exclusive minus one millisecond).
    // Strict '<' follows the research contract and avoids using a bar at the
    // exact decision timestamp.
    static const Candle* latestClosedBefore(const KlineSeries& series,
                                            std::int64_t decisionTimeMs) {
        const Candle* found = nullptr;
        for (const auto& candle : series.candles) {
            if (candle.closeTimeMs < decisionTimeMs) found = &candle;
            else break;
        }
        return found;
    }

    static std::int64_t bucketStart(std::int64_t timestampMs,
                                    UtcCalendarInterval interval) {
        const std::int64_t day = floorDiv(timestampMs, kDayMs);
        const CivilDate date = civilFromDays(day);
        std::int64_t firstDay = day;
        if (interval == UtcCalendarInterval::Week) {
            // 1970-01-01 was Thursday; Monday-based weekday offset is 3.
            firstDay = day - floorMod(day + 3, 7);
        } else if (interval == UtcCalendarInterval::Month ||
                   interval == UtcCalendarInterval::Quarter ||
                   interval == UtcCalendarInterval::Year) {
            int month = date.month;
            if (interval == UtcCalendarInterval::Quarter)
                month = ((month - 1) / 3) * 3 + 1;
            if (interval == UtcCalendarInterval::Year) month = 1;
            firstDay = daysFromCivil(date.year, static_cast<unsigned>(month), 1);
        }
        return firstDay * kDayMs;
    }

    static std::int64_t nextBucketStart(std::int64_t startMs,
                                        UtcCalendarInterval interval) {
        if (interval == UtcCalendarInterval::Day) return startMs + kDayMs;
        if (interval == UtcCalendarInterval::Week) return startMs + 7 * kDayMs;
        const CivilDate d = civilFromDays(startMs / kDayMs);
        int year = d.year;
        int month = static_cast<int>(d.month);
        if (interval == UtcCalendarInterval::Month) ++month;
        if (interval == UtcCalendarInterval::Quarter) month += 3;
        if (interval == UtcCalendarInterval::Year) ++year;
        while (month > 12) { month -= 12; ++year; }
        return daysFromCivil(year, static_cast<unsigned>(month), 1) * kDayMs;
    }

    static const char* intervalName(UtcCalendarInterval interval) {
        switch (interval) {
        case UtcCalendarInterval::Day: return "1d";
        case UtcCalendarInterval::Week: return "1w";
        case UtcCalendarInterval::Month: return "1M";
        case UtcCalendarInterval::Quarter: return "1q";
        case UtcCalendarInterval::Year: return "1y";
        }
        return "unknown";
    }

private:
    static constexpr std::int64_t kMinuteMs = 60'000;
    static constexpr std::int64_t kDayMs = 86'400'000;

    struct CivilDate { int year; unsigned month; unsigned day; };

    static std::int64_t floorDiv(std::int64_t a, std::int64_t b) {
        std::int64_t q = a / b, r = a % b;
        return q - (r < 0 ? 1 : 0);
    }
    static std::int64_t floorMod(std::int64_t a, std::int64_t b) {
        const auto r = a % b;
        return r < 0 ? r + b : r;
    }
    static CivilDate civilFromDays(std::int64_t z) {
        z += 719468;
        const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
        const unsigned doe = static_cast<unsigned>(z - era * 146097);
        const unsigned yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
        int y = static_cast<int>(yoe) + static_cast<int>(era * 400);
        const unsigned doy = doe - (365*yoe + yoe/4 - yoe/100);
        const unsigned mp = (5*doy + 2)/153;
        const unsigned d = doy - (153*mp+2)/5 + 1;
        const unsigned m = mp + (mp < 10 ? 3 : -9);
        y += (m <= 2);
        return {y, m, d};
    }
    static std::int64_t daysFromCivil(int y, unsigned m, unsigned d) {
        y -= m <= 2;
        const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
        const unsigned yoe = static_cast<unsigned>(y - era * 400);
        const unsigned doy = (153*(m + (m > 2 ? -3 : 9)) + 2)/5 + d - 1;
        const unsigned doe = yoe*365 + yoe/4 - yoe/100 + doy;
        return era*146097 + static_cast<std::int64_t>(doe) - 719468;
    }
    static bool validCandle(const Candle& c) {
        return c.closeTimeMs >= c.openTimeMs &&
            std::isfinite(c.open) && std::isfinite(c.high) &&
            std::isfinite(c.low) && std::isfinite(c.close) &&
            std::isfinite(c.volume) && c.open > 0 && c.high > 0 && c.low > 0 && c.close > 0 &&
            c.volume >= 0 && c.high >= c.low && c.high >= c.open &&
            c.high >= c.close && c.low <= c.open && c.low <= c.close;
    }
};

} // namespace market
