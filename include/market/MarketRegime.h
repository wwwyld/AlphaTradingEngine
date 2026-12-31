#pragma once

namespace market {

// Confirmed market regimes used by historical strategy routing.
// Unknown is fail-closed: no new entry may be opened in this state.
enum class Regime {
    Unknown,
    Uptrend,
    Downtrend,
    Range
};

} // namespace market
