#include "account/AccountManager.h"
#include "account/FillEvent.h"
#include "core/EventBus.h"

namespace account {

class AccountEventHandler
{
public:
    AccountEventHandler(EventBus& bus, AccountManager& account)
        : account_(account)
    {
        bus.subscribe([this](const Event& event) {
            if (event.type == EventType::TRADE) {
                account_.onFill(toFillEvent(event));
            }
        });
    }

private:
    AccountManager& account_;
};

}
