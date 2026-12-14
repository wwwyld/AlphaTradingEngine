#include "core/Diagnose.h"
#include "utils/SimpleJson.h"
#include "exchange/BinanceMarketDataFeed.h"
#include "exchange/SymbolFilters.h"

std::vector<DiagnoseResult> Diagnose::run(const FuturesAPI& api,
                                          const std::string& profile,
                                          RunMode mode,
                                          const std::string& listenKey) {
    std::vector<DiagnoseResult> results;

    results.push_back({"param_profile", !profile.empty(), profile.empty() ? "profile is empty" : "profile ok"});
    results.push_back({"param_run_mode", runModeToString(mode) != "", "run mode parsed"});

    if (mode == RunMode::PAPER) {
        const auto server = api.getServerTime();
        const bool serverOk = !server.empty() && SimpleJson::hasKey(server, "serverTime");
        results.push_back({"public_server_time", serverOk,
                           serverOk ? "Binance public server time reachable" : "public server time check failed"});
        const auto filtersRaw = api.getExchangeInfoRaw();
        const auto filters = exchange::parseSymbolFilters(filtersRaw, "BTCUSDT");
        const bool filtersOk = filters.isValid();
        results.push_back({"btc_symbol_filters", filtersOk,
                           filtersOk ? "BTCUSDT quantity filters available" : "BTCUSDT exchange filters unavailable"});
        if (serverOk && filtersOk) {
            exchange::BinanceMarketDataFeed feed(api);
            exchange::BinanceMarketSnapshot snapshot;
            std::string reason;
            const bool marketOk = feed.fetchClosedSnapshot(snapshot, reason, "BTCUSDT", 150);
            results.push_back({"public_market_snapshot", marketOk,
                               marketOk ? "BTCUSDT closed 15m/1h/4h candles and mark price available" : reason});
        } else {
            results.push_back({"public_market_snapshot", false,
                               "skipped because public connectivity or symbol filters failed"});
        }
        results.push_back({"paper_no_credentials", true,
                           "PAPER mode uses public market data and local simulated execution; API keys are not required"});
        return results;
    }

    const auto server = api.getServerTime();
    const bool serverOk = !server.empty() && SimpleJson::hasKey(server, "serverTime");
    results.push_back({"connectivity_server_time", serverOk, serverOk ? "server time reachable" : "server time check failed"});

    std::string lk = listenKey.empty() ? api.startUserDataStream() : listenKey;
    const bool wsOk = !lk.empty();
    results.push_back({"websocket_listen_key", wsOk, wsOk ? "listenKey acquired" : "failed to acquire listenKey"});

    const auto account = api.getAccountSnapshot();
    const bool keyOk = !account.empty() && !SimpleJson::hasKey(account, "error");
    results.push_back({"api_key_permission", keyOk, keyOk ? "account snapshot accessible" : "account snapshot failed"});

    return results;
}
