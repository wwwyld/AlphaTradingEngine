#pragma once

#include "market/MarketRegime.h"
#include "market/MarketSentiment.h"
#include "market/RegimeClassifier.h"

#include <algorithm>
#include <cmath>

namespace market {

enum class TrendStrength { Weak, Moderate, Strong, Unavailable };
enum class VolatilityBand { Low, Normal, High, Unavailable };
enum class MatrixSetup { NoTrade, TrendPullback, TrendBreakout, RangeMeanReversion };

struct DecisionMatrixConfig {
    double weakEfficiencyMax = 0.25;
    double strongEfficiencyMin = 0.55;
    double weakSlopeMax = 0.001;
    double strongSlopeMin = 0.003;
    double lowAtrPercentMax = 0.0025;
    double highAtrPercentMin = 0.0080;
    double highVolWeakTrendRiskMultiplier = 0.0;
    double highVolStrongTrendRiskMultiplier = 0.65;
    double moderateTrendRiskMultiplier = 0.85;
    double weakTrendRiskMultiplier = 0.70;
    double rangeLowVolRiskMultiplier = 0.85;
    double rangeNormalVolRiskMultiplier = 1.0;
};

struct MatrixDecision {
    Regime regime = Regime::Unknown;
    TrendStrength trendStrength = TrendStrength::Unavailable;
    VolatilityBand volatility = VolatilityBand::Unavailable;
    SentimentBand sentiment = SentimentBand::Unavailable;
    MatrixSetup setup = MatrixSetup::NoTrade;
    double riskMultiplier = 0.0;
    bool allowEntry = false;
    const char* reason = "matrix_unavailable";
};

// Deterministic 3 x 3 x 3 x 5 decision matrix:
// regime x trend strength x volatility x sentiment.
// Sentiment changes risk only; it never reverses or invents direction.
class MarketDecisionMatrix {
public:
    explicit MarketDecisionMatrix(DecisionMatrixConfig config = {}) : config_(config) {}

    MatrixDecision evaluate(Regime regime, const RegimeFeatures& features,
                            const SentimentAssessment& sentiment) const {
        MatrixDecision out;
        out.regime = regime;
        out.sentiment = sentiment.band;
        if (!features.valid || !std::isfinite(features.atrPercent) ||
            !std::isfinite(features.emaLongSlope) ||
            !std::isfinite(features.rangeEfficiency) ||
            features.atrPercent < 0.0 || features.rangeEfficiency < 0.0 ||
            features.rangeEfficiency > 1.0 || regime == Regime::Unknown) {
            out.reason = "invalid_features_or_unknown_regime";
            return out;
        }

        const double slope = std::abs(features.emaLongSlope);
        if (features.rangeEfficiency >= config_.strongEfficiencyMin ||
            slope >= config_.strongSlopeMin) out.trendStrength = TrendStrength::Strong;
        else if (features.rangeEfficiency <= config_.weakEfficiencyMax &&
                 slope <= config_.weakSlopeMax) out.trendStrength = TrendStrength::Weak;
        else out.trendStrength = TrendStrength::Moderate;

        if (features.atrPercent < config_.lowAtrPercentMax)
            out.volatility = VolatilityBand::Low;
        else if (features.atrPercent >= config_.highAtrPercentMin)
            out.volatility = VolatilityBand::High;
        else out.volatility = VolatilityBand::Normal;

        double structuralRisk = 1.0;
        if (regime == Regime::Range) {
            if (out.volatility == VolatilityBand::High) {
                out.reason = "range_high_volatility_no_trade";
                return out;
            }
            out.setup = MatrixSetup::RangeMeanReversion;
            structuralRisk = out.volatility == VolatilityBand::Low
                ? config_.rangeLowVolRiskMultiplier
                : config_.rangeNormalVolRiskMultiplier;
        } else {
            out.setup = MatrixSetup::TrendPullback;
            if (out.trendStrength == TrendStrength::Weak &&
                out.volatility == VolatilityBand::High) {
                out.setup = MatrixSetup::NoTrade;
                out.reason = "weak_trend_high_volatility_no_trade";
                return out;
            }
            if (out.volatility == VolatilityBand::High &&
                out.trendStrength == TrendStrength::Strong) {
                out.setup = MatrixSetup::TrendBreakout;
                structuralRisk = config_.highVolStrongTrendRiskMultiplier;
            }
            else if (out.trendStrength == TrendStrength::Moderate)
                structuralRisk = config_.moderateTrendRiskMultiplier;
            else if (out.trendStrength == TrendStrength::Weak)
                structuralRisk = config_.weakTrendRiskMultiplier;
        }

        const double sentimentRisk = sentiment.valid ? sentiment.riskMultiplier : 1.0;
        if (!std::isfinite(structuralRisk) || structuralRisk <= 0.0 ||
            structuralRisk > 1.0 || !std::isfinite(sentimentRisk) ||
            sentimentRisk <= 0.0 || sentimentRisk > 1.0) {
            out.setup = MatrixSetup::NoTrade;
            out.reason = "invalid_risk_multiplier";
            return out;
        }
        out.riskMultiplier = std::min(1.0, structuralRisk * sentimentRisk);
        out.allowEntry = out.riskMultiplier > 0.0;
        out.reason = out.allowEntry ? "matrix_entry_allowed" : "matrix_zero_risk_no_trade";
        return out;
    }

private:
    DecisionMatrixConfig config_;
};

} // namespace market
