#pragma once

#include "Order.h"
#include <string>

namespace execution {

class ExecutionGateway {
public:
    virtual ~ExecutionGateway() = default;

    virtual bool send(const Order& order) = 0;

    virtual bool cancel(const std::string& id) = 0;
};

}
