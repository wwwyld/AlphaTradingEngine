#include "exchange/HistoricalKlineDownloader.h"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr std::int64_t kStep = 15LL * 60 * 1000;

std::string pageJson(std::int64_t start, std::int64_t end, int limit) {
    std::string json = "[";
    int count = 0;
    for (std::int64_t open = start; open <= end && count < limit; open += kStep) {
        if (count) json += ",";
        const double price = 50000.0 + static_cast<double>(open / kStep);
        json += "[" + std::to_string(open) + ",\"" + std::to_string(price) +
            "\",\"" + std::to_string(price + 10.0) + "\",\"" +
            std::to_string(price - 10.0) + "\",\"" + std::to_string(price + 1.0) +
            "\",\"1.5\"," + std::to_string(open + kStep - 1) + "]";
        ++count;
    }
    json += "]";
    return json;
}
}

int main() {
    std::vector<std::int64_t> requestedStarts;
    exchange::HistoricalKlineDownloader downloader(
        [&](const std::string& symbol, const std::string& interval,
            std::int64_t start, std::int64_t end, int limit) {
            if (symbol != "BTCUSDT" || interval != "15m") return std::string{};
            requestedStarts.push_back(start);
            return pageJson(start, end, limit);
        });

    const auto result = downloader.downloadClosed(
        "BTCUSDT", "15m", 0, 5 * kStep, 2, 10);
    if (!result.valid || result.series.candles.size() != 5 ||
        result.pagesFetched != 3 || requestedStarts.size() != 3) {
        std::cerr << "pagination failed: " << result.error << "\n";
        return 1;
    }
    if (requestedStarts[0] != 0 || requestedStarts[1] != 2 * kStep ||
        requestedStarts[2] != 4 * kStep) {
        std::cerr << "pagination cursor did not advance by interval\n";
        return 2;
    }
    for (const auto& candle : result.series.candles) {
        if (candle.closeTimeMs >= 5 * kStep) {
            std::cerr << "download included a candle not closed at server time\n";
            return 3;
        }
    }

    exchange::HistoricalKlineDownloader empty([](
        const std::string&, const std::string&, std::int64_t, std::int64_t, int) {
        return std::string{};
    });
    const auto failed = empty.downloadClosed("BTCUSDT", "15m", 0, 5 * kStep, 2, 10);
    if (failed.valid || failed.error != "empty_historical_kline_response") {
        std::cerr << "empty response must fail closed\n";
        return 4;
    }

    const auto capped = downloader.downloadClosed(
        "BTCUSDT", "15m", 0, 5 * kStep, 2, 1);
    if (capped.valid || capped.error != "historical_kline_max_pages_reached") {
        std::cerr << "page cap must not return a partial dataset as valid\n";
        return 5;
    }

    const auto unsupported = downloader.downloadClosed(
        "BTCUSDT", "2m", 0, 5 * kStep, 2, 10);
    if (unsupported.valid || unsupported.error != "invalid_download_configuration") {
        std::cerr << "unsupported interval must be rejected\n";
        return 6;
    }

    exchange::HistoricalKlineDownloader gap([](
        const std::string&, const std::string&, std::int64_t, std::int64_t, int) {
        return std::string(R"json([[0,"50000","50010","49990","50001","1",899999],[1800000,"50002","50012","49992","50003","1",2699999]])json");
    });
    const auto gapResult = gap.downloadClosed("BTCUSDT", "15m", 0, 5 * kStep, 2, 10);
    if (gapResult.valid || gapResult.error != "historical_kline_gap_within_page") {
        std::cerr << "missing candle interval must be rejected\\n";
        return 7;
    }

    exchange::HistoricalKlineDownloader missingFirst(
        [](const std::string&, const std::string&, std::int64_t start,
           std::int64_t end, int limit) {
            return pageJson(start + kStep, end, limit);
        });
    const auto missingFirstResult = missingFirst.downloadClosed(
        "BTCUSDT", "15m", 0, 5 * kStep, 2, 10);
    if (missingFirstResult.valid ||
        missingFirstResult.error != "historical_kline_missing_first_expected_candle") {
        std::cerr << "missing first requested candle must be rejected\n";
        return 8;
    }

    exchange::HistoricalKlineDownloader truncatedTail(
        [](const std::string&, const std::string&, std::int64_t start,
           std::int64_t end, int) {
            return pageJson(start, end, 1);
        });
    const auto truncatedResult = truncatedTail.downloadClosed(
        "BTCUSDT", "15m", 0, 5 * kStep, 2, 10);
    if (truncatedResult.valid ||
        truncatedResult.error != "historical_kline_incomplete_requested_range") {
        std::cerr << "truncated final response must be rejected\n";
        return 9;
    }

    const auto unalignedStart = downloader.downloadClosed(
        "BTCUSDT", "15m", 1, 5 * kStep, 2, 10);
    if (!unalignedStart.valid || unalignedStart.series.candles.size() != 4 ||
        unalignedStart.series.candles.front().openTimeMs != kStep) {
        std::cerr << "unaligned start must begin at the first candle open after it\n";
        return 10;
    }

    std::cout << "historical kline downloader tests passed\n";
    return 0;
}
