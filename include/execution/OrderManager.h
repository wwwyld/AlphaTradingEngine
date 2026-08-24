#pragma once

#include "Order.h"
#include <unordered_map>

namespace execution {

enum class OrderState {
    CREATED,
    SUBMITTED,
    FILLED,
    CANCELLED,
    REJECTED
};

class OrderManager {
public:
    bool create(const Order& order) {
        states_[order.id] = OrderState::CREATED;
        return true;
    }

    bool updateState(const std::string& id, OrderState state) {
        states_[id] = state;
        return true;
    }

    OrderState getState(const std::string& id) const {
        auto it = states_.find(id);
        if (it == states_.end()) {
            return OrderState::REJECTED;
        }
        return it->second;
    }

private:
    std::unordered_map<std::string, OrderState> states_;
};

}
