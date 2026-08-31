#pragma once

#include "Order.h"
#include <string>
#include <unordered_map>

namespace execution {

enum class OrderState {
    CREATED,
    SUBMITTED,
    ACCEPTED,
    PARTIAL_FILLED,
    FILLED,
    CANCELLED,
    REJECTED,
    FAILED
};

class OrderManager {
public:
    bool create(const Order& order) {
        if (order.id.empty() || states_.find(order.id) != states_.end()) return false;
        states_[order.id] = OrderState::CREATED;
        return true;
    }

    bool updateState(const std::string& id, OrderState state) {
        const auto it = states_.find(id);
        if (it == states_.end() || !isValidTransition(it->second, state)) return false;
        it->second = state;
        return true;
    }

    OrderState getState(const std::string& id) const {
        const auto it = states_.find(id);
        return it == states_.end() ? OrderState::FAILED : it->second;
    }

private:
    static bool isValidTransition(OrderState from, OrderState to) {
        if (from == OrderState::CREATED) return to == OrderState::SUBMITTED || to == OrderState::REJECTED || to == OrderState::FAILED;
        if (from == OrderState::SUBMITTED) return to == OrderState::ACCEPTED || to == OrderState::REJECTED || to == OrderState::FAILED || to == OrderState::CANCELLED;
        if (from == OrderState::ACCEPTED) return to == OrderState::PARTIAL_FILLED || to == OrderState::FILLED || to == OrderState::CANCELLED || to == OrderState::FAILED;
        if (from == OrderState::PARTIAL_FILLED) return to == OrderState::PARTIAL_FILLED || to == OrderState::FILLED || to == OrderState::CANCELLED || to == OrderState::FAILED;
        return false;
    }

    std::unordered_map<std::string, OrderState> states_;
};

}
