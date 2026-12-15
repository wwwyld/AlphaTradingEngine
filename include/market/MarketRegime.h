#pragma once
#include <array>
#include <cstddef>
#include <cmath>

namespace market {
enum class Regime : std::size_t { Unknown = 0, Uptrend, Downtrend, Range };
constexpr std::size_t kRegimeCount = 3;
inline constexpr std::array<Regime, kRegimeCount> kKnownRegimes{{
    Regime::Uptrend, Regime::Downtrend, Regime::Range
}};
inline const char* toString(Regime regime) {
    switch (regime) {
    case Regime::Uptrend: return "uptrend";
    case Regime::Downtrend: return "downtrend";
    case Regime::Range: return "range";
    case Regime::Unknown: default: return "unknown";
    }
}
struct RegimeScores {
    std::array<double, kRegimeCount> values{};
    bool isValid() const {
        for (double value : values)
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        return true;
    }
    double score(Regime regime) const {
        for (std::size_t i = 0; i < kKnownRegimes.size(); ++i)
            if (kKnownRegimes[i] == regime) return values[i];
        return 0.0;
    }
    Regime strongest() const {
        std::size_t best = 0;
        for (std::size_t i = 1; i < values.size(); ++i)
            if (values[i] > values[best]) best = i;
        return values[best] > 0.0 ? kKnownRegimes[best] : Regime::Unknown;
    }
};
} // namespace market
