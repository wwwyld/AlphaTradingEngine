#include "core/Diagnose.h"
#include "utils/SimpleJson.h"

std::vector<DiagnoseResult> Diagnose::run(const FuturesAPI& api,
                                          const std::string& profile,
                                          RunMode mode,
                                          const std::string& listenKey) {
    std::vector<DiagnoseResult> results;

    results.push_back({"param_profile", !profile.empty(), profile.empty() ? "profile is empty" : "profile ok"});
    results.push_back({"param_run_mode", runModeToString(mode) != "", "run mode parsed"});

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
