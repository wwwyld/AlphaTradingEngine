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
        if (event.type != EventType::TRADE || event.accountApplied ||
            event.qty <= 0.0 || event.price <= 0.0) return;
        account_.onFill(toFillEvent(event));
    }

private:
    AccountManager& account_;
};

}
