#include "market/BinanceFundingRateClient.h"
#include "utils/HttpClient.h"
#include "utils/SimpleJson.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <regex>
#include <sstream>
#include <vector>

namespace market {
namespace {
bool validSymbol(const std::string& s) {
    return !s.empty() && s.size() <= 32 &&
        std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        });
}
bool parseFinite(const std::string& s, double& v) {
    char* end = nullptr;
    v = std::strtod(s.c_str(), &end);
    return end != s.c_str() && end && *end == '\0' && std::isfinite(v);
}
}
bool FundingRate::isValid() const {
    return fundingTimeMs >= 0 && std::isfinite(fundingRate) &&
           std::isfinite(markPrice) && markPrice >= 0.0;
}
bool FundingRateSeries::isValid() const {
    if (symbol.empty() || rates.empty()) return false;
    for (std::size_t i = 0; i < rates.size(); ++i) {
        if (!rates[i].isValid()) return false;
        if (i && rates[i].fundingTimeMs <= rates[i-1].fundingTimeMs) return false;
    }
    return true;
}
bool BinanceFundingRateClient::parseResponse(const std::string& json,
                                              const std::string& symbol,
                                              FundingRateSeries& output,
                                              std::string& error) {
    output = {}; error.clear();
    if (!validSymbol(symbol)) { error = "invalid symbol"; return false; }
    if (json.empty() || json.front() != '[') { error = "invalid funding-rate JSON array; response prefix: " + json.substr(0, 240); return false; }
    FundingRateSeries parsed; parsed.symbol = symbol;
    const std::regex objectPattern(R"re(\{[^{}]*\})re");
    for (std::sregex_iterator it(json.begin(), json.end(), objectPattern), end; it != end; ++it) {
        const std::string obj = it->str();
        const auto time = SimpleJson::extractInt64(obj, "fundingTime");
        const auto rate = SimpleJson::extractString(obj, "fundingRate");
        const auto mark = SimpleJson::extractString(obj, "markPrice");
        if (!time || !rate) { error = "funding-rate object missing required fields"; return false; }
        FundingRate item; item.fundingTimeMs = *time;
        if (!parseFinite(*rate, item.fundingRate)) { error = "invalid fundingRate"; return false; }
        if (mark && !parseFinite(*mark, item.markPrice)) { error = "invalid markPrice"; return false; }
        if (!item.isValid()) { error = "invalid funding-rate values"; return false; }
        if (!parsed.rates.empty() && item.fundingTimeMs <= parsed.rates.back().fundingTimeMs) {
            error = "funding timestamps are not strictly increasing"; return false;
        }
        parsed.rates.push_back(item);
    }
    if (!parsed.isValid()) { error = "empty or invalid funding-rate series"; return false; }
    output = std::move(parsed); return true;
}
FundingRateFetchResult BinanceFundingRateClient::fetchHistorical(const std::string& symbol,
                                                                  std::int64_t startTimeMs,
                                                                  std::int64_t endTimeMs) const {
    FundingRateFetchResult result;
    if (!validSymbol(symbol) || startTimeMs < 0 || endTimeMs <= startTimeMs) {
        result.error = "invalid funding-rate request range"; return result;
    }
    constexpr std::size_t pageLimit = 1000;
    constexpr std::size_t maxPages = 10000;
    std::int64_t cursor = startTimeMs;
    result.series.symbol = symbol;
    for (std::size_t page = 0; page < maxPages && cursor <= endTimeMs; ++page) {
        const std::string url = "https://fapi.binance.com/fapi/v1/fundingRate?symbol=" +
            symbol + "&startTime=" + std::to_string(cursor) +
            "&endTime=" + std::to_string(endTimeMs) +
            "&limit=" + std::to_string(pageLimit);
        const auto response = HttpClient::get(url);
        if (response.empty()) { result.error = "empty funding-rate response"; return result; }
        FundingRateSeries pageSeries; std::string parseError;
        if (!parseResponse(response, symbol, pageSeries, parseError)) {
            result.error = "funding-rate page parse failed: " + parseError; return result;
        }
        const auto oldSize = result.series.rates.size();
        for (const auto& item : pageSeries.rates) {
            if (item.fundingTimeMs < startTimeMs || item.fundingTimeMs > endTimeMs) continue;
            if (!result.series.rates.empty() &&
                item.fundingTimeMs <= result.series.rates.back().fundingTimeMs) continue;
            result.series.rates.push_back(item);
        }
        if (result.series.rates.size() == oldSize) break;
        const auto last = result.series.rates.back().fundingTimeMs;
        if (last >= endTimeMs || pageSeries.rates.size() < pageLimit) break;
        if (last == std::numeric_limits<std::int64_t>::max()) {
            result.error = "funding-rate pagination overflow"; return result;
        }
        cursor = last + 1;
    }
    if (!result.series.isValid()) { result.error = "no valid funding rates returned"; return result; }
    result.ok = true; return result;
}
}
