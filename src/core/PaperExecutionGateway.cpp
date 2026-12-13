#include "core/PaperExecutionGateway.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
PaperExecutionGateway::PaperExecutionGateway(Execution& execution, double feeRate, double slippageBps)
    : execution_(execution), feeRate_(feeRate), slippageBps_(slippageBps) {
    if (!std::isfinite(feeRate_) || feeRate_ < 0.0 || feeRate_ > 0.01 ||
        !std::isfinite(slippageBps_) || slippageBps_ < 0.0 || slippageBps_ > 100.0)
        throw std::invalid_argument("invalid_paper_execution_cost_configuration");
}
double PaperExecutionGateway::positionQty() const { return execution_.positionQty(); }
ExecutionReport PaperExecutionGateway::submit(const Signal& signal,const std::string& timestamp,const std::string& traceId) {
    return execution_.submitOrder(signal,timestamp,traceId);
}
ExecutionReport PaperExecutionGateway::fill(long long orderId,double qty,double price,const std::string& timestamp) {
    const auto orders = execution_.openOrders();
    const auto it = std::find_if(orders.begin(), orders.end(),
        [orderId](const OrderRecord& order) { return order.orderId == orderId; });
    if (it == orders.end()) return execution_.onFill(orderId, qty, price, timestamp);
    const double slippage = slippageBps_ / 10000.0;
    const double adjustedPrice = it->side == "BUY" ? price * (1.0 + slippage) : price * (1.0 - slippage);
    auto report = execution_.onFill(orderId, qty, adjustedPrice, timestamp);
    if (report.tradeEvent.type == EventType::TRADE) {
        report.feePaid = qty * adjustedPrice * feeRate_;
        report.tradeEvent.fee = report.feePaid;
    }
    return report;
}
