#pragma once

#include "AccountManager.h"
#include "FillEvent.h"
#include "../core/Event.h"
#include "../core/EventBus.h"

namespace account {

class AccountEventHandler
{
public:
    AccountEventHandler(EventBus& bus, AccountManager& account)
        : account_(account)
    {
        bus.subscribe([this](const ::Event& event) { onEvent(event); });
    }

    void onEvent(const ::Event& event)
    {
        if (event.type == EventType::FUNDING) {
            if (!std::isfinite(event.fee) || event.fee < 0.0) return;
            if (event.action.rfind("PAY|", 0) == 0) account_.applyCashAdjustment(-event.fee);
            else if (event.action.rfind("RECEIVE|", 0) == 0) account_.applyCashAdjustment(event.fee);
            return;
        }
        if (event.type != EventType::TRADE || event.qty <= 0.0 || event.price <= 0.0) return;
        const auto fill = toFillEvent(event);
        if (!fill.has_value()) return;
        account_.onFill(*fill);
    }

private:
    AccountManager& account_;
};

}
