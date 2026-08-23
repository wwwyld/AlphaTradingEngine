#include <cassert>
#include "domain/Account.h"
#include "domain/Trade.h"

using namespace alpha;

int main()
{
    Account account(10000.0);

    Trade trade;
    trade.tradeId = "trade-1";
    trade.orderId = "order-1";
    trade.symbol = "BTCUSDT";
    trade.price = 60000.0;
    trade.quantity = 0.1;
    trade.fee = 1.0;

    account.updateTrade(trade);

    auto positions = account.positions();
    assert(positions.at("BTCUSDT").quantity == 0.1);

    return 0;
}
