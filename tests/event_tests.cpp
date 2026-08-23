#include "core/EventBus.h"
#include <cassert>

int main()
{
    EventBus bus;

    bool received = false;

    bus.subscribe([&](const Event& event) {
        if (event.type == EventType::TRADE_EXECUTED &&
            event.symbol == "BTCUSDT") {
            received = true;
        }
    });

    Event event;
    event.type = EventType::TRADE_EXECUTED;
    event.symbol = "BTCUSDT";
    event.quantity = 1.0;

    bus.publish(event);

    assert(received);

    return 0;
}
