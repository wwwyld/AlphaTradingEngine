#include "core/PaperExecution.h"
#include <cmath>

PaperExecution::PaperExecution(Execution& execution, PaperConfig config)
    : execution(execution), paperConfig(config) {}

double PaperExecution::applySlippage(double price, const std::string& side) const {
    const double slip = price * (paperConfig.slippageBps / 10000.0);
    return (side == "BUY") ? price + slip : price - slip;
}

double PaperExecution::calculateFee(double notional, bool taker) const {
    const double feeBps = taker ? paperConfig.takerFeeBps : paperConfig.makerFeeBps;
    return std::abs(notional) * (feeBps / 10000.0);
}

ExecutionReport PaperExecution::simulateFill(long long orderId,
                                               double marketPrice,
                                               double fillQty,
                                               const std::string& side,
                                               const std::string& timestamp) {
    if (fillQty <= 0.0 || marketPrice <= 0.0) {
        ExecutionReport empty;
        return empty;
    }

    const double fillPrice = applySlippage(marketPrice, side);
    auto report = execution.onFill(orderId, fillQty, fillPrice, timestamp);

    const double fee = calculateFee(fillQty * fillPrice, true);
    totalFees += fee;
    report.realizedPnl -= fee;

    return report;
}
