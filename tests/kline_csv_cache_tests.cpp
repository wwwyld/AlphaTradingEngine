#include "exchange/KlineCsvCache.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main() {
    const std::string path = "test_btcusdt_15m_cache.csv";
    std::filesystem::remove(path);
    std::filesystem::remove(path + ".tmp");

    market::KlineSeries source{"BTCUSDT", "15m", {
        {0, 899999, 50000.125, 50100.5, 49900.25, 50050.75, 12.345},
        {900000, 1799999, 50050.75, 50200.0, 50000.0, 50150.25, 9.876}
    }};
    std::string error;
    if (!exchange::KlineCsvCache::save(path, source, &error)) {
        std::cerr << "cache save failed: " << error << "\n";
        return 1;
    }

    market::KlineSeries loaded;
    if (!exchange::KlineCsvCache::load(path, loaded, &error)) {
        std::cerr << "cache load failed: " << error << "\n";
        return 2;
    }
    if (loaded.symbol != source.symbol || loaded.interval != source.interval ||
        loaded.candles.size() != source.candles.size() ||
        loaded.candles[0].open != source.candles[0].open ||
        loaded.candles[1].volume != source.candles[1].volume) {
        std::cerr << "cache round-trip changed candle data\n";
        return 3;
    }

    // The production Python csv.writer emits CRLF; the reader must accept it.
    {
        std::ofstream crlf(path, std::ios::binary | std::ios::trunc);
        crlf << "ALPHA_KLINES_V1\r\nBTCUSDT,15m\r\n"
             << "0,899999,50000.125,50100.5,49900.25,50050.75,12.345\r\n";
    }
    market::KlineSeries crlfLoaded;
    if (!exchange::KlineCsvCache::load(path, crlfLoaded, &error) ||
        crlfLoaded.candles.size() != 1 ||
        crlfLoaded.candles[0].volume != 12.345) {
        std::cerr << "CRLF cache must load successfully: " << error << "\n";
        return 4;
    }

    {
        std::ofstream corrupt(path, std::ios::trunc);
        corrupt << "ALPHA_KLINES_V1\nBTCUSDT,15m\n0,899999,50000,broken,49900,50000,1\n";
    }
    market::KlineSeries rejected;
    if (exchange::KlineCsvCache::load(path, rejected, &error) ||
        error != "invalid_numeric_cache_field") {
        std::cerr << "corrupt cache must be rejected\n";
        return 5;
    }

    std::filesystem::remove(path);
    std::filesystem::remove(path + ".tmp");
    std::cout << "kline CSV cache tests passed\n";
    return 0;
}
