#pragma once

#include "market/MarketRegime.h"

#include <cstdint>
#include <stdexcept>

namespace market {

struct RegimeStateMachineConfig {
    double enterConfidence = 0.70;
    double exitConfidence = 0.45;
    double minAdvantage = 0.10;
    unsigned confirmBars = 2;
    unsigned cooldownBars = 2;
};

struct RegimeUpdate {
    bool accepted = false;
    bool changed = false;
    Regime previous = Regime::Unknown;
    Regime current = Regime::Unknown;
    Regime candidate = Regime::Unknown;
    unsigned consecutiveBars = 0;
    unsigned cooldownRemaining = 0;
    const char* reason = "not_updated";
};

// Call once per CLOSED 1h candle. This component classifies and confirms state;
// it does not place orders or infer scores from raw candles.
class RegimeStateMachine {
public:
    explicit RegimeStateMachine(RegimeStateMachineConfig config = {})
        : config_(config) {
        if (!std::isfinite(config_.enterConfidence) ||
            !std::isfinite(config_.exitConfidence) ||
            !std::isfinite(config_.minAdvantage) ||
            config_.enterConfidence <= 0.0 || config_.enterConfidence > 1.0 ||
            config_.exitConfidence < 0.0 ||
            config_.exitConfidence >= config_.enterConfidence ||
            config_.minAdvantage < 0.0 || config_.minAdvantage > 1.0 ||
            config_.confirmBars == 0) {
            throw std::invalid_argument("invalid regime state machine configuration");
        }
    }

    RegimeUpdate update(const RegimeScores& scores,
                        std::int64_t candleCloseTimeMs,
                        bool closedBar = true) {
        RegimeUpdate result;
        result.previous = current_;
        result.current = current_;
        result.candidate = pending_;
        result.consecutiveBars = pendingBars_;
        result.cooldownRemaining = cooldownRemaining_;

        if (!closedBar) {
            result.reason = "forming_candle_ignored";
            return result;
        }
        if (!scores.isValid()) {
            result.reason = "invalid_regime_scores";
            return result;
        }
        if (candleCloseTimeMs <= lastCloseTimeMs_) {
            result.reason = "stale_or_out_of_order_candle";
            return result;
        }

        result.accepted = true;
        lastCloseTimeMs_ = candleCloseTimeMs;

        if (cooldownRemaining_ > 0) {
            --cooldownRemaining_;
            result.reason = "cooldown_active";
            result.cooldownRemaining = cooldownRemaining_;
            return result;
        }

        const Regime strongest = scores.strongest();
        const double strongestScore = scores.score(strongest);
        Regime desired = current_;

        if (current_ == Regime::Unknown) {
            desired = strongestScore >= config_.enterConfidence
                ? strongest : Regime::Unknown;
        } else {
            const double currentScore = scores.score(current_);
            if (currentScore < config_.exitConfidence) {
                desired = strongestScore >= config_.enterConfidence
                    ? strongest : Regime::Unknown;
            } else if (strongest != current_ &&
                       strongestScore >= config_.enterConfidence &&
                       strongestScore >= currentScore + config_.minAdvantage) {
                desired = strongest;
            }
        }

        if (desired == current_) {
            clearPending();
            result.reason = "current_regime_retained";
            result.candidate = current_;
            result.consecutiveBars = 0;
            return result;
        }

        if (desired != pending_) {
            pending_ = desired;
            pendingBars_ = 1;
        } else {
            ++pendingBars_;
        }

        result.candidate = pending_;
        result.consecutiveBars = pendingBars_;

        if (pendingBars_ >= config_.confirmBars) {
            current_ = pending_;
            clearPending();
            cooldownRemaining_ = config_.cooldownBars;
            result.changed = true;
            result.current = current_;
            result.candidate = current_;
            result.consecutiveBars = 0;
            result.cooldownRemaining = cooldownRemaining_;
            result.reason = "regime_transition_confirmed";
            return result;
        }

        result.reason = "candidate_pending_confirmation";
        return result;
    }

    Regime current() const { return current_; }
    Regime pending() const { return pending_; }
    unsigned pendingBars() const { return pendingBars_; }
    unsigned cooldownRemaining() const { return cooldownRemaining_; }

private:
    void clearPending() {
        pending_ = Regime::Unknown;
        pendingBars_ = 0;
    }

    RegimeStateMachineConfig config_;
    Regime current_ = Regime::Unknown;
    Regime pending_ = Regime::Unknown;
    unsigned pendingBars_ = 0;
    unsigned cooldownRemaining_ = 0;
    std::int64_t lastCloseTimeMs_ = -1;
};

} // namespace market
