#pragma once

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

}
