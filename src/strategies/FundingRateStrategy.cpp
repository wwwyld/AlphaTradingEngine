#include "strategies/FundingRateStrategy.h"

FundingRateStrategy::FundingRateStrategy(double triggerRate, double defaultQty)
    : triggerRate(triggerRate), defaultQty(defaultQty), lastPrice(0.0) {}

std::optional<Signal> FundingRateStrategy::onMarketData(const MarketData& tick) {
    Signal s;
    s.symbol = tick.symbol;
    s.qty = defaultQty;
    s.confidence = 0.5;

    // funding rate very negative + price stabilizing => mean-reversion long
    if (tick.fundingRate < -triggerRate) {
        s.action = SignalAction::BUY;
        s.confidence = 0.8;
        s.reason = "negative funding mean reversion";
    } else if (tick.fundingRate > triggerRate) {
        // funding rate very positive => short carry
        s.action = SignalAction::SELL;
        s.confidence = 0.8;
        s.reason = "positive funding carry short";
    } else {
        s.action = SignalAction::HOLD;
        s.reason = "funding in neutral range";
    }

    // Low momentum filter: if signal and price moves against entry strongly, skip.
    if (lastPrice > 0.0) {
        const double move = (tick.markPrice - lastPrice) / lastPrice;
        if ((s.action == SignalAction::BUY && move < -0.003) ||
            (s.action == SignalAction::SELL && move > 0.003)) {
            s.action = SignalAction::HOLD;
            s.confidence = 0.2;
            s.reason = "momentum filter veto";
        }
    }

    lastPrice = tick.markPrice;
    return s;
}
