#pragma once

#include "AccountManager.h"
#include "FillEvent.h"
#include "../core/Event.h"

namespace account {

class AccountEventHandler
{
public:
    explicit AccountEventHandler(AccountManager& account)
        : account_(account) {}

    void onEvent(const ::Event& event)
    {
        if (event.type != EventType::TRADE || event.qty <= 0.0 || event.price < 0.0) {
            return;
        }

        account_.onFill(toFillEvent(event));
    }

private:
    AccountManager& account_;
};

}
