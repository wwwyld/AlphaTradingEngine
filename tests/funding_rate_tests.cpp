#include "market/BinanceFundingRateClient.h"
#include "market/FundingRateCsvStore.h"
#include <cstdio>
#include <iostream>
int main() {
    const std::string fixture =
        R"([{"symbol":"BTCUSDT","fundingTime":1000,"fundingRate":"0.00010000","markPrice":"65000.0"},{"symbol":"BTCUSDT","fundingTime":2000,"fundingRate":"-0.00005000","markPrice":"65100.0"}])";
    market::FundingRateSeries series; std::string error;
    if (!market::BinanceFundingRateClient::parseResponse(fixture, "BTCUSDT", series, error)) {
        std::cerr << error << "\n"; return 1;
    }
    if (series.rates.size() != 2 || series.rates[1].fundingRate >= 0) return 2;
    market::FundingRateSeries bad;
    if (market::BinanceFundingRateClient::parseResponse("{}", "BTCUSDT", bad, error)) return 3;
    const std::string path = "funding_rate_test.csv";
    if (!market::FundingRateCsvStore::save(path, series, error)) return 4;
    market::FundingRateSeries loaded;
    if (!market::FundingRateCsvStore::load(path, "BTCUSDT", loaded, error)) return 5;
    if (loaded.rates.size() != series.rates.size()) return 6;
    std::remove(path.c_str());
    std::cout << "funding rate tests passed\n"; return 0;
}
