#pragma once
#include "core/IExecutionGateway.h"
class PaperExecutionGateway final : public IExecutionGateway {
public:
 explicit PaperExecutionGateway(Execution& execution) : execution_(execution) {}
 bool isLive() const noexcept override { return false; }
 std::string name() const override { return "PaperExecutionGateway"; }
 double positionQty() const override;
 ExecutionReport submit(const Signal& signal,const std::string& timestamp,const std::string& traceId) override;
 ExecutionReport fill(long long orderId,double qty,double price,const std::string& timestamp) override;
private:
 Execution& execution_;
};
