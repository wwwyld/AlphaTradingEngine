#pragma once

#include <functional>
#include <string>

namespace core {

struct TradingEvent {
    std::string type;
    std::string symbol;
    double value = 0.0;
};

class TradingLoop {
public:
    using Handler = std::function<void(const TradingEvent&)>;

    void setMarketHandler(Handler handler)
    {
        marketHandler_ = std::move(handler);
    }

    void onMarketEvent(const TradingEvent& event)
    {
        if (marketHandler_) {
            marketHandler_(event);
        }
    }

private:
    Handler marketHandler_;
};

} // namespace core
