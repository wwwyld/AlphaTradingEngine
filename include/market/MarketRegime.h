#pragma once

#include <array>
#include <cstddef>
#include <cmath>

namespace market {

enum class Regime : std::size_t {
    Unknown = 0,
    Accumulation,
    MarkupInitiation,
    Markup,
    Distribution,
    Markdown,
    Capitulation
};

constexpr std::size_t kRegimeCount = 6;

inline constexpr std::array<Regime, kRegimeCount> kKnownRegimes{{
    Regime::Accumulation,
    Regime::MarkupInitiation,
    Regime::Markup,
    Regime::Distribution,
    Regime::Markdown,
    Regime::Capitulation
}};

inline const char* toString(Regime regime) {
    switch (regime) {
    case Regime::Accumulation: return "accumulation";
    case Regime::MarkupInitiation: return "markup_initiation";
    case Regime::Markup: return "markup";
    case Regime::Distribution: return "distribution";
    case Regime::Markdown: return "markdown";
    case Regime::Capitulation: return "capitulation";
    case Regime::Unknown: default: return "unknown";
    }
}

struct RegimeScores {
    // Scores are normalized confidence values in [0, 1].
    // Index order follows kKnownRegimes.
    std::array<double, kRegimeCount> values{};

    bool isValid() const {
        for (double value : values) {
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) {
                return false;
            }
        }
        return true;
    }

    double score(Regime regime) const {
        for (std::size_t i = 0; i < kKnownRegimes.size(); ++i) {
            if (kKnownRegimes[i] == regime) return values[i];
        }
        return 0.0;
    }

    Regime strongest() const {
        std::size_t best = 0;
        for (std::size_t i = 1; i < values.size(); ++i) {
            if (values[i] > values[best]) best = i;
        }
        return values[best] > 0.0 ? kKnownRegimes[best] : Regime::Unknown;
    }
};

} // namespace market
