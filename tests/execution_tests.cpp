#include "execution/OrderManager.h"

#include <iostream>

int main()
{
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
