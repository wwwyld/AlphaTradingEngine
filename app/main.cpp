#include "core/Engine.h"
#include "utils/Logger.h"
#include <iostream>

int main()
{
    Engine engine;
    Logger logger;

    engine.eventBus.subscribe([&](const Event& e) {
        logger.onEvent(e);
        std::cout << "[event] type=" << static_cast<int>(e.type)
                  << " symbol=" << e.symbol
                  << " action=" << e.action
                  << " price=" << e.price
                  << " qty=" << e.qty << "\n";
    });

    engine.run();

    return 0;
}
