#pragma once
#include "core/Execution.h"
#include <string>

struct PaperConfig {
    double slippageBps = 5.0;   // 5 basis points slippage on market orders
    double takerFeeBps = 4.0;   // 0.04% taker fee
    double makerFeeBps = 2.0;   // 0.02% maker fee
};

class PaperExecution {
public:
    explicit PaperExecution(Execution& execution, PaperConfig config = {});

    // Simulate a market-order fill with slippage and fees applied.
    // side must be "BUY" or "SELL". fillQty is the quantity to fill.
    ExecutionReport simulateFill(long long orderId,
                                 double marketPrice,
                                 double fillQty,
                                 const std::string& side,
                                 const std::string& timestamp);

    double totalFeesPaid() const { return totalFees; }
    const PaperConfig& config() const { return paperConfig; }

private:
    double applySlippage(double price, const std::string& side) const;
    double calculateFee(double notional, bool taker) const;

    Execution& execution;
    PaperConfig paperConfig;
    double totalFees = 0.0;
};
