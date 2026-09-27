#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "account/FillEvent.h"
#include "core/EventBus.h"

#include <cmath>
#include <iostream>

namespace {

bool closeTo(double a, double b) {
    return std::abs(a - b) < 1e-9;
}

int testAccountFlow() {
    account::AccountManager manager(10000.0);

    account::FillEvent buy;
    buy.symbol = "BTCUSDT";
    buy.quantity = 1.0;
    buy.price = 5000.0;
    buy.isBuy = true;
    manager.onFill(buy);

    const auto* position = manager.positions().get("BTCUSDT");
    if (!position || !closeTo(position->quantity, 1.0) || !closeTo(position->averagePrice, 5000.0)) return 1;
    if (!closeTo(manager.account().cash, 5000.0)) return 2;

    manager.markToMarket("BTCUSDT", 5500.0);
    if (!closeTo(manager.pnl().unrealizedPnL, 500.0)) return 3;
    if (!closeTo(manager.account().equity, 10500.0)) return 4;

    return 0;
}

int testTradeEventBridge() {
    EventBus bus;
    account::AccountManager manager(10000.0);
    account::AccountEventHandler handler(bus, manager);

    Event event;
    event.type = EventType::TRADE;
    event.symbol = "ETHUSDT";
    event.action = "BUY";
    event.price = 2000.0;
    event.qty = 2.0;
    bus.publish(event);

    const auto* position = manager.positions().get("ETHUSDT");
    if (!position || !closeTo(position->quantity, 2.0)) return 1;
    if (!closeTo(manager.account().cash, 6000.0)) return 2;
    return 0;
}

}

int main() {
    const int accountResult = testAccountFlow();
    if (accountResult != 0) {
        std::cerr << "account flow test failed: " << accountResult << '\n';
        return accountResult;
    }

    const int bridgeResult = testTradeEventBridge();
    if (bridgeResult != 0) {
        std::cerr << "trade event bridge test failed: " << bridgeResult << '\n';
        return bridgeResult;
    }

    std::cout << "account tests passed\n";
    return 0;
}
