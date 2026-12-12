#pragma once
#include "core/Execution.h"
#include "core/Signal.h"
#include <string>
class IExecutionGateway {
public:
 virtual ~IExecutionGateway() = default;
 virtual bool isLive() const noexcept = 0;
 virtual std::string name() const { return "UNKNOWN"; }
 virtual double positionQty() const = 0;
 virtual ExecutionReport submit(const Signal& signal,const std::string& timestamp,const std::string& traceId) = 0;
 virtual ExecutionReport fill(long long orderId,double qty,double price,const std::string& timestamp) = 0;
};
