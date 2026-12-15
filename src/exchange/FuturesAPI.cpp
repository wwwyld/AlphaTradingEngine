#include "exchange/FuturesAPI.h"
#include "utils/HttpClient.h"
#include "utils/Signer.h"
#include "utils/SimpleJson.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>
#include <vector>

FuturesAPI::FuturesAPI(std::string apiKey, std::string secretKey)
    : apiKey(std::move(apiKey)), secretKey(std::move(secretKey)) {}

std::string FuturesAPI::getKlinesRaw(const std::string& symbol, const std::string& interval, int limit) const {
    if (symbol.empty() || limit < 1 || limit > 1500) return {};
    for (const unsigned char ch : symbol) {
        if (!std::isalnum(ch)) return {};
    }
    static const std::vector<std::string> allowedIntervals = {
        "1m", "3m", "5m", "15m", "30m", "1h", "2h", "4h",
        "6h", "8h", "12h", "1d", "3d", "1w", "1M"
    };
    if (std::find(allowedIntervals.begin(), allowedIntervals.end(), interval) == allowedIntervals.end()) return {};
    const std::string url = "https://fapi.binance.com/fapi/v1/klines?symbol=" + symbol +
                            "&interval=" + interval + "&limit=" + std::to_string(limit);
    return HttpClient::get(url);
}

std::string FuturesAPI::getKlinesRangeRaw(const std::string& symbol,
                                                   const std::string& interval,
                                                   std::int64_t startTimeMs,
                                                   std::int64_t endTimeMs,
                                                   int limit) const {
    if (symbol.empty() || startTimeMs < 0 || endTimeMs <= 0 ||
        startTimeMs > endTimeMs || limit < 1 || limit > 1500) return {};
    for (const unsigned char ch : symbol) {
        if (!std::isalnum(ch)) return {};
    }
    static const std::vector<std::string> allowedIntervals = {
        "1m", "3m", "5m", "15m", "30m", "1h", "2h", "4h",
        "6h", "8h", "12h", "1d", "3d", "1w", "1M"
    };
    if (std::find(allowedIntervals.begin(), allowedIntervals.end(), interval) == allowedIntervals.end())
        return {};
    const std::string url = "https://fapi.binance.com/fapi/v1/klines?symbol=" + symbol +
        "&interval=" + interval + "&startTime=" + std::to_string(startTimeMs) +
        "&endTime=" + std::to_string(endTimeMs) + "&limit=" + std::to_string(limit);
    return HttpClient::get(url);
}

std::string FuturesAPI::getExchangeInfoRaw() const {
    return HttpClient::get("https://fapi.binance.com/fapi/v1/exchangeInfo");
}

std::string FuturesAPI::getMarkPriceRaw(const std::string& symbol) const {
    if (symbol.empty()) return {};
    for (const unsigned char ch : symbol) {
        if (!std::isalnum(ch)) return {};
    }
    return HttpClient::get("https://fapi.binance.com/fapi/v1/premiumIndex?symbol=" + symbol);
}

std::string FuturesAPI::getFundingRateHistoryRaw(const std::string& symbol,
                                                        std::int64_t startTimeMs,
                                                        std::int64_t endTimeMs,
                                                        int limit) const {
    if (symbol.empty() || limit < 1 || limit > 1000 ||
        startTimeMs < 0 || endTimeMs < 0 ||
        (startTimeMs > 0 && endTimeMs > 0 && startTimeMs > endTimeMs)) return {};
    for (const unsigned char ch : symbol) {
        if (!std::isalnum(ch)) return {};
    }

    std::string url = "https://fapi.binance.com/fapi/v1/fundingRate?symbol=" + symbol;
    if (startTimeMs > 0) url += "&startTime=" + std::to_string(startTimeMs);
    if (endTimeMs > 0) url += "&endTime=" + std::to_string(endTimeMs);
    url += "&limit=" + std::to_string(limit);
    return HttpClient::get(url);
}

std::vector<FundingRateEvent> FuturesAPI::parseFundingRateHistory(
    const std::string& raw, const std::string& expectedSymbol) {
    std::vector<FundingRateEvent> events;
    if (raw.empty() || expectedSymbol.empty() || raw.find("\"error\"") != std::string::npos) return events;
    const std::regex objectPattern(R"(\{[^{}]*\})");
    const auto parseNumeric = [](const std::string& object, const std::string& key) -> std::optional<double> {
        if (const auto text = SimpleJson::extractString(object, key)) {
            try { const double value = std::stod(*text); if (std::isfinite(value)) return value; }
            catch (...) { return std::nullopt; }
        }
        if (const auto value = SimpleJson::extractDouble(object, key)) {
            if (std::isfinite(*value)) return *value;
        }
        return std::nullopt;
    };
    for (std::sregex_iterator it(raw.begin(), raw.end(), objectPattern), end; it != end; ++it) {
        const std::string object = it->str();
        const auto symbol = SimpleJson::extractString(object, "symbol");
        const auto time = SimpleJson::extractInt64(object, "fundingTime");
        const auto rate = parseNumeric(object, "fundingRate");
        const auto mark = parseNumeric(object, "markPrice");
        if (!symbol || *symbol != expectedSymbol || !time || *time <= 0 ||
            !rate || !mark || *mark <= 0.0) continue;
        events.push_back({*symbol, *time, *rate, *mark});
    }
    std::sort(events.begin(), events.end(), [](const FundingRateEvent& a, const FundingRateEvent& b) {
        return a.fundingTimeMs < b.fundingTimeMs;
    });
    events.erase(std::unique(events.begin(), events.end(), [](const FundingRateEvent& a, const FundingRateEvent& b) {
        return a.fundingTimeMs == b.fundingTimeMs;
    }), events.end());
    return events;
}

std::optional<double> FuturesAPI::parseMarkPrice(const std::string& raw) {
    auto value = SimpleJson::extractString(raw, "markPrice");
    if (!value) {
        if (auto numeric = SimpleJson::extractDouble(raw, "markPrice")) value = std::to_string(*numeric);
    }
    if (!value) return std::nullopt;
    try {
        const double price = std::stod(*value);
        if (!std::isfinite(price) || price <= 0.0) return std::nullopt;
        return price;
    } catch (...) {
        return std::nullopt;
    }
}

std::string FuturesAPI::getServerTime() const {
    const auto text = HttpClient::get("https://fapi.binance.com/fapi/v1/time");
    if (text.empty()) {
        return R"({"error":"empty response"})";
    }
    return text;
}

std::string FuturesAPI::getAccountSnapshot() const {
    const auto server = getServerTime();
    const auto serverTime = SimpleJson::extractInt64(server, "serverTime");
    if (!serverTime.has_value()) {
        return R"({"error":"failed to fetch server time"})";
    }

    const std::string query = "timestamp=" + std::to_string(serverTime.value());
    const std::string signature = Signer::hmacSha256Hex(secretKey, query);
    const std::string url =
        "https://fapi.binance.com/fapi/v2/account?" + query + "&signature=" + signature;

    const auto text = HttpClient::get(url, {"X-MBX-APIKEY: " + apiKey});
    if (text.empty()) {
        return R"({"error":"empty response"})";
    }
    return text;
}

std::string FuturesAPI::getOrderRaw(const std::string& symbol, long long orderId) const {
    const auto server = getServerTime();
    const auto serverTime = SimpleJson::extractInt64(server, "serverTime");
    if (!serverTime.has_value()) {
        return R"({"error":"failed to fetch server time"})";
    }

    const std::string query = "symbol=" + symbol + "&orderId=" + std::to_string(orderId) +
                              "&timestamp=" + std::to_string(serverTime.value());
    const std::string signature = Signer::hmacSha256Hex(secretKey, query);
    const std::string url =
        "https://fapi.binance.com/fapi/v1/order?" + query + "&signature=" + signature;

    const auto text = HttpClient::get(url, {"X-MBX-APIKEY: " + apiKey});
    if (text.empty()) {
        return R"({"error":"empty response"})";
    }
    return text;
}


std::string FuturesAPI::placeMarketOrderRaw(const std::string& symbol, const std::string& side, double qty, const std::string& clientOrderId) const {
    const auto server = getServerTime();
    const auto serverTime = SimpleJson::extractInt64(server, "serverTime");
    if (!serverTime.has_value()) {
        return R"({"error":"failed to fetch server time"})";
    }

    std::string query = "symbol=" + symbol + "&side=" + side +
                        "&type=MARKET&quantity=" + std::to_string(qty);
    if (!clientOrderId.empty()) query += "&newClientOrderId=" + clientOrderId;
    query += "&timestamp=" + std::to_string(serverTime.value());
    const std::string signature = Signer::hmacSha256Hex(secretKey, query);
    const std::string body = query + "&signature=" + signature;

    const auto text = HttpClient::post("https://fapi.binance.com/fapi/v1/order",
                                       body,
                                       {"X-MBX-APIKEY: " + apiKey,
                                        "Content-Type: application/x-www-form-urlencoded"});
    if (text.empty()) {
        return R"({"error":"empty response"})";
    }
    return text;
}

ExchangeOrderReport FuturesAPI::parseOrderReport(const std::string& raw) const {
    ExchangeOrderReport report;
    report.orderId = SimpleJson::extractInt64(raw, "orderId").value_or(0);
    report.symbol = SimpleJson::extractString(raw, "symbol").value_or("");
    report.side = SimpleJson::extractString(raw, "side").value_or("");
    if (auto q = SimpleJson::extractDouble(raw, "executedQty"); q.has_value()) report.filledQty = q.value();
    else if (auto qs = SimpleJson::extractString(raw, "executedQty"); qs.has_value()) report.filledQty = std::stod(qs.value());

    if (auto p = SimpleJson::extractDouble(raw, "avgPrice"); p.has_value()) report.avgFillPrice = p.value();
    else if (auto ps = SimpleJson::extractString(raw, "avgPrice"); ps.has_value()) report.avgFillPrice = std::stod(ps.value());

    const auto status = SimpleJson::extractString(raw, "status").value_or("NEW");
    if (status == "FILLED") report.status = OrderStatus::FILLED;
    else if (status == "PARTIALLY_FILLED") report.status = OrderStatus::PARTIALLY_FILLED;
    else if (status == "CANCELED") report.status = OrderStatus::CANCELED;
    else if (status == "REJECTED") report.status = OrderStatus::REJECTED;
    else report.status = OrderStatus::NEW;

    return report;
}

std::string FuturesAPI::startUserDataStream() const {
    const auto text = HttpClient::post("https://fapi.binance.com/fapi/v1/listenKey", "", {"X-MBX-APIKEY: " + apiKey});
    if (text.empty()) return "";
    return SimpleJson::extractString(text, "listenKey").value_or("");
}

bool FuturesAPI::keepAliveListenKey(const std::string& listenKey) const {
    if (listenKey.empty()) return false;
    const std::string body = "listenKey=" + listenKey;
    const auto text = HttpClient::put("https://fapi.binance.com/fapi/v1/listenKey", body, {"X-MBX-APIKEY: " + apiKey});
    return !text.empty() && SimpleJson::hasKey(text, "listenKey");
}


bool FuturesAPI::validateOrderParams(const std::string& symbol, const std::string& side, double qty, std::string& reason) const {
    if (symbol.empty()) { reason = "symbol empty"; return false; }
    if (side != "BUY" && side != "SELL") { reason = "side invalid"; return false; }
    if (!(qty > 0.0) || qty > 1000000.0) { reason = "qty invalid"; return false; }
    return true;
}
