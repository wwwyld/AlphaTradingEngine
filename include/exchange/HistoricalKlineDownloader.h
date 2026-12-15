#pragma once

#include "exchange/FuturesAPI.h"
#include "exchange/KlineParser.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace exchange {

struct HistoricalKlineDownloadResult {
    bool valid = false;
    std::string error;
    market::KlineSeries series;
    std::size_t pagesFetched = 0;
};

class HistoricalKlineDownloader {
public:
    using FetchPage = std::function<std::string(
        const std::string&, const std::string&, std::int64_t, std::int64_t, int)>;

    explicit HistoricalKlineDownloader(FetchPage fetchPage)
        : fetchPage_(std::move(fetchPage)) {}

    explicit HistoricalKlineDownloader(const FuturesAPI& api)
        : fetchPage_([&api](const std::string& symbol, const std::string& interval,
                            std::int64_t start, std::int64_t end, int limit) {
              return api.getKlinesRangeRaw(symbol, interval, start, end, limit);
          }) {}

    // serverTimeMs is the exchange server timestamp, not the local machine clock.
    // The end bound is derived so only candles fully closed by serverTimeMs are fetched.
    HistoricalKlineDownloadResult downloadClosed(
        const std::string& symbol, const std::string& interval,
        std::int64_t startTimeMs, std::int64_t serverTimeMs,
        int pageLimit = 1500, std::size_t maxPages = 1000) const {
        HistoricalKlineDownloadResult out;
        out.series.symbol = symbol;
        out.series.interval = interval;
        const std::int64_t duration = klineIntervalDurationMs(interval);
        if (!fetchPage_ || symbol.empty() || startTimeMs < 0 ||
            serverTimeMs <= 0 || duration <= 0 ||
            pageLimit < 1 || pageLimit > 1500 || maxPages == 0) {
            out.error = "invalid_download_configuration";
            return out;
        }
        if (serverTimeMs < duration) {
            out.error = "server_time_before_first_closed_candle";
            return out;
        }

        const std::int64_t lastClosedOpenTime = ((serverTimeMs - duration) / duration) * duration;
        const std::int64_t remainder = startTimeMs % duration;
        if (remainder != 0 && startTimeMs > INT64_MAX - (duration - remainder)) {
            out.error = "historical_kline_start_time_overflow";
            return out;
        }
        const std::int64_t firstExpectedOpenTime = remainder == 0
            ? startTimeMs : startTimeMs + (duration - remainder);
        if (firstExpectedOpenTime > lastClosedOpenTime) {
            out.error = "requested_range_contains_no_closed_candles";
            return out;
        }

        std::int64_t cursor = firstExpectedOpenTime;
        while (cursor <= lastClosedOpenTime && out.pagesFetched < maxPages) {
            const std::string raw = fetchPage_(symbol, interval, cursor,
                                               lastClosedOpenTime, pageLimit);
            if (raw.empty()) {
                out.error = "empty_historical_kline_response";
                return out;
            }
            const auto page = parseBinanceKlines(symbol, interval, raw);
            if (!page.isValid()) {
                out.error = "malformed_historical_kline_page";
                return out;
            }
            if (page.candles.size() > static_cast<std::size_t>(pageLimit)) {
                out.error = "historical_kline_page_exceeds_limit";
                return out;
            }

            const auto firstOpen = page.candles.front().openTimeMs;
            const auto lastOpen = page.candles.back().openTimeMs;
            if (firstOpen != cursor || lastOpen > lastClosedOpenTime ||
                lastOpen < firstOpen) {
                out.error = out.series.candles.empty()
                    ? "historical_kline_missing_first_expected_candle"
                    : "historical_kline_pagination_did_not_start_at_cursor";
                return out;
            }
            if (firstOpen % duration != 0) {
                out.error = "historical_kline_open_time_not_interval_aligned";
                return out;
            }
            for (std::size_t i = 0; i < page.candles.size(); ++i) {
                const auto& candle = page.candles[i];
                if (candle.openTimeMs > INT64_MAX - (duration - 1) ||
                    candle.closeTimeMs != candle.openTimeMs + duration - 1) {
                    out.error = "historical_kline_close_time_mismatch";
                    return out;
                }
                if (i > 0 && candle.openTimeMs - page.candles[i - 1].openTimeMs != duration) {
                    out.error = "historical_kline_gap_within_page";
                    return out;
                }
            }
            if (!out.series.candles.empty()) {
                const auto previousOpen = out.series.candles.back().openTimeMs;
                if (firstOpen <= previousOpen) {
                    out.error = "historical_kline_pagination_did_not_advance";
                    return out;
                }
                if (firstOpen - previousOpen != duration) {
                    out.error = "historical_kline_gap_between_pages";
                    return out;
                }
            }

            out.series.candles.insert(out.series.candles.end(),
                                      page.candles.begin(), page.candles.end());
            ++out.pagesFetched;

            if (page.candles.size() < static_cast<std::size_t>(pageLimit)) {
                if (lastOpen != lastClosedOpenTime) {
                    out.error = "historical_kline_incomplete_requested_range";
                    return out;
                }
                out.valid = out.series.isValid();
                if (!out.valid) out.error = "downloaded_series_failed_validation";
                return out;
            }
            if (lastOpen > INT64_MAX - duration) {
                out.error = "historical_kline_cursor_overflow";
                return out;
            }
            const std::int64_t nextCursor = lastOpen + duration;
            if (nextCursor <= cursor) {
                out.error = "historical_kline_pagination_stalled";
                return out;
            }
            cursor = nextCursor;
        }

        if (cursor <= lastClosedOpenTime) {
            out.error = "historical_kline_max_pages_reached";
            return out;
        }
        if (out.series.candles.empty() ||
            out.series.candles.back().openTimeMs != lastClosedOpenTime) {
            out.error = "historical_kline_incomplete_requested_range";
            return out;
        }
        out.valid = out.series.isValid();
        if (!out.valid) out.error = "downloaded_series_failed_validation";
        return out;
    }

private:
    FetchPage fetchPage_;
};

} // namespace exchange
