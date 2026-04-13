#include "core/Engine.h"
#include "core/Event.h"
#include <iostream>
#include <chrono>
#include <thread>

Engine::Engine() {}

void Engine::run()
{
    for (int i = 0; i < 5; i++)
    {
        Event e;
        e.type = EventType::MARKET;
        e.symbol = "BTCUSDT";
        e.action = "TICK";
        e.price = 65000 + i * 10;
        e.qty = 1;
        e.timestamp = "2026-04-13";

        eventBus.publish(e);

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}
