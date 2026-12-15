#include "execution/OrderManager.h"
#include "execution/PaperAccountStateStore.h"

#include <cstdio>
#include <cmath>
#include <fstream>

#include <iostream>

int main()
{
    {
        const std::string checkpointPath = "test_paper_account_checkpoint.csv";
        std::remove(checkpointPath.c_str());
        execution::PaperAccountStateStore store(checkpointPath);
        execution::PaperAccountCheckpoint saved;
        saved.initialEquity = 100.0;
        saved.cash = 36.0; saved.equity = 101.25; saved.margin = 65.25; saved.available = 36.0;
        saved.positionQty = 0.001; saved.averagePrice = 65000.0;
        saved.realizedPnL = 1.75; saved.unrealizedPnL = 0.25; saved.totalFees = 0.5;
        saved.totalFundingCashImpact = -0.25; saved.lastProcessedFundingTimeMs = 1710000000000LL;
        saved.protectionActive = true; saved.stopPrice = 64000.0; saved.targetPrice = 67000.0;
        saved.lastEntrySignalTime = 123456; saved.lastMarkTime = 123999; saved.lastMarkPrice = 65250.0;
        std::string error;
        if (!store.save(saved, error)) { std::cerr << "first save: " << error << '\n'; return 10; }
        execution::PaperAccountCheckpoint loaded;
        if (!store.load(loaded, error)) { std::cerr << "first load: " << error << '\n'; return 11; }
        if (loaded.positionQty != saved.positionQty || loaded.stopPrice != saved.stopPrice ||
            loaded.lastEntrySignalTime != saved.lastEntrySignalTime || loaded.totalFees != saved.totalFees ||
            loaded.lastMarkPrice != saved.lastMarkPrice || loaded.totalFundingCashImpact != saved.totalFundingCashImpact ||
            loaded.lastProcessedFundingTimeMs != saved.lastProcessedFundingTimeMs) {
            std::cerr << "round-trip field mismatch\\n"; return 12;
        }
        // A second checkpoint must atomically replace the first one.
        saved.cash = 35.0;
        saved.equity = 100.25;
        saved.realizedPnL = 0.75;
        saved.available = 35.0;
        saved.lastMarkTime = 124000;
        if (!store.save(saved, error)) { std::cerr << "second save: " << error << '\n'; return 14; }
        if (!store.load(loaded, error)) { std::cerr << "second load: " << error << '\n'; return 15; }
        if (loaded.cash != 35.0 || loaded.lastMarkTime != 124000) {
            std::cerr << "replacement field mismatch\\n"; return 17;
        }
        execution::PaperAccountCheckpoint invalid = saved;
        invalid.available += 5.0;
        if (store.save(invalid, error)) { std::cerr << "invalid collateral accepted\\n"; return 16; }
        { std::ofstream corrupt(checkpointPath, std::ios::app); corrupt << "BROKEN"; }
        if (store.load(loaded, error)) { std::cerr << "corrupt checkpoint accepted\\n"; return 13; }
        std::remove(checkpointPath.c_str());
    }
    {
        const int versions[] = {2, 3};
        for (const int version : versions) {
            const std::string legacyPath = "test_paper_account_v" + std::to_string(version) + ".csv";
            std::remove(legacyPath.c_str());
            execution::PaperAccountStateStore legacyStore(legacyPath);
            std::string legacyError;
            execution::PaperAccountCheckpoint legacy;
            legacy.schemaVersion = version;
            legacy.initialEquity = version == 2 ? 100.0 : 10000.0;
            legacy.cash = legacy.equity = legacy.available = legacy.initialEquity;
            if (!legacyStore.save(legacy, legacyError)) return 18;
            execution::PaperAccountCheckpoint legacyLoaded;
            if (!legacyStore.load(legacyLoaded, legacyError)) return 19;
            if (legacyLoaded.schemaVersion != version ||
                legacyLoaded.initialEquity != legacy.initialEquity ||
                legacyLoaded.totalFundingCashImpact != 0.0 ||
                legacyLoaded.lastProcessedFundingTimeMs != 0) return 20;
            std::remove(legacyPath.c_str());
        }
    }
    execution::OrderManager manager;

    execution::Order order;
    order.id = "test-1";
    order.symbol = "BTCUSDT";
    order.quantity = 1.0;

    if (!manager.create(order)) return 1;
    if (manager.create(order)) return 2;
    if (!manager.updateState(order.id, execution::OrderState::SUBMITTED)) return 3;
    if (!manager.updateState(order.id, execution::OrderState::ACCEPTED)) return 4;
    if (!manager.updateState(order.id, execution::OrderState::FILLED)) return 5;
    if (manager.updateState(order.id, execution::OrderState::CANCELLED)) return 6;

    std::cout << "execution tests passed\n";
    return 0;
}
