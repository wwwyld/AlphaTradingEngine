#pragma once
#include "core/IExecutionGateway.h"
class PaperExecutionGateway final : public IExecutionGateway {
public:
    explicit PaperExecutionGateway(Execution& execution, double feeRate = 0.0004,
                                   double slippageBps = 2.0);
    bool isLive() const noexcept override { return false; }
    double positionQty() const override;
    ExecutionReport submit(const Signal& signal,const std::string& timestamp,const std::string& traceId) override;
    ExecutionReport fill(long long orderId,double qty,double price,const std::string& timestamp) override;
private:
    Execution& execution_;
    double feeRate_;
    double slippageBps_;
};
