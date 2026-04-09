#include <iostream>
#include <cstdlib>
#include "exchange/BinanceClient.h"

int main() {

    const char* api = std::getenv("BINANCE_API_KEY");
    const char* sec = std::getenv("BINANCE_SECRET_KEY");

    std::string apiKey = api ? api : "";
    std::string secret  = sec ? sec : "";

    if (apiKey.empty() || secret.empty()) {
        std::cerr << "Missing API keys (BINANCE_API_KEY / BINANCE_SECRET_KEY)" << std::endl;
        return 1;
    }

    BinanceClient client(apiKey, secret);

    auto data = client.getAccountBalance();

    if (data.empty() || !data.contains("balances") || !data["balances"].is_array()) {
        std::cerr << "Invalid API response" << std::endl;
        std::cout << data.dump(2) << std::endl;
        return 1;
    }

    std::cout << "=== ACCOUNT BALANCE ===" << std::endl;

    for (auto& b : data["balances"]) {

        double free = 0.0;
        double locked = 0.0;

        try {
            free = std::stod(b.value("free", "0"));
            locked = std::stod(b.value("locked", "0"));
        } catch (...) {
            continue;
        }

        if (free > 0 || locked > 0) {
            std::cout << b.value("asset", "UNKNOWN")
                      << " | free=" << free
                      << " locked=" << locked
                      << std::endl;
        }
    }

    return 0;
}
