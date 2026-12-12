#include "core/PaperExecutionGateway.h"
double PaperExecutionGateway::positionQty() const { return execution_.positionQty(); }
ExecutionReport PaperExecutionGateway::submit(const Signal& signal,const std::string& timestamp,const std::string& traceId) {
 return execution_.submitOrder(signal,timestamp,traceId);
}
ExecutionReport PaperExecutionGateway::fill(long long orderId,double qty,double price,const std::string& timestamp) {
 return execution_.onFill(orderId,qty,price,timestamp);
}
