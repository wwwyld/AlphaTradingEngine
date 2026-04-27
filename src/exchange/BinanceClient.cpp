#include "exchange/BinanceClient.h"
#include "utils/HttpClient.h"
#include "utils/Signer.h"
#include "utils/SimpleJson.h"

BinanceClient::BinanceClient(const std::string& apiKey, const std::string& secretKey)
    : apiKey(apiKey), secretKey(secretKey) {}

long long BinanceClient::getServerTime() {
    const auto buffer = HttpClient::get("https://api.binance.com/api/v3/time");
    if (buffer.empty()) {
        return 0;
    }

    const auto value = SimpleJson::extractInt64(buffer, "serverTime");
    return value.value_or(0);
}

std::string BinanceClient::sign(const std::string& data) {
    return Signer::hmacSha256Hex(secretKey, data);
}

std::string BinanceClient::getAccountBalance() {
    const long long ts = getServerTime();
    if (ts == 0) {
        return R"({"error":"failed to get server time"})";
    }

    const std::string query = "timestamp=" + std::to_string(ts);
    const std::string signature = sign(query);

    const std::string url =
        "https://api.binance.com/api/v3/account?" + query + "&signature=" + signature;

    const auto buffer = HttpClient::get(url, {"X-MBX-APIKEY: " + apiKey});
    if (buffer.empty()) {
        return R"({"error":"empty response from Binance"})";
    }

    return buffer;
}
