#pragma once

#include "market/Candle.h"
#include "research/CrossMarginAccountModel.h"
#include "research/SharedTrendGridPortfolioExecution.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace research {

struct G40MarginTierSchedule {
    std::int64_t effectiveFromMs = 0;
    double liquidationFeeRate = 0.0;
    bool affectsExistingPositions = false;
    std::vector<CrossMarginBracket> brackets;
};

struct G40CrossMarginConfig {
    double initialWalletBalance = 10000.0;
    double targetLeverage = 5.0;
    // Zero preserves full-equity sizing; a positive value caps pre-fee stop risk
    // as a fraction of wallet balance while keeping targetLeverage as a hard ceiling.
    double maxStopRiskFraction = 0.0;
    bool requireWeekly12MomentumBearish = false;
    bool requireWeekly4And12MomentumBearish = false;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
    // Static schedule remains useful for isolated unit tests. Historical runs
    // should provide dated tierSchedules so risk-tier changes are replayed.
    double liquidationFeeRate = 0.0;
    std::vector<CrossMarginBracket> brackets;
    std::vector<G40MarginTierSchedule> tierSchedules;
};

struct G40CrossMarginTrade {
    std::uint64_t orderId = 0;
    std::size_t entryBar = 0;
    std::size_t exitBar = 0;
    double quantity = 0.0;
    double targetNotional = 0.0;
    double approvedNotional = 0.0;
    double entryPrice = 0.0;
    double exitPrice = 0.0;
    double stopPrice = 0.0;
    double stopRiskUsdt = 0.0;
    double entrySlippageUsdt = 0.0;
    double exitSlippageUsdt = 0.0;
    double totalSlippageUsdt = 0.0;
    double initialMargin = 0.0;
    double actualGrossLeverage = 0.0;
    double liquidationPriceAtEntry = 0.0;
    double targetPrice = 0.0;
    double grossPnl = 0.0;
    double entryFee = 0.0;
    double exitFee = 0.0;
    double liquidationFee = 0.0;
    double funding = 0.0;
    double netPnl = 0.0;
    std::string exitReason;
};

struct G40CrossMarginMinute {
    std::int64_t timestampMs = 0;
    double markPrice = 0.0;
    double walletBalance = 0.0;
    double marginBalance = 0.0;
    double maintenanceMargin = 0.0;
    double availableBalance = 0.0;
    double marginRatio = 0.0;
    double liquidationPrice = 0.0;
    bool inPosition = false;
    bool liquidationTriggered = false;
    bool markPriceAvailable = true;
};

struct G40CrossMarginResult {
    bool valid = false;
    std::string error;
    double initialWalletBalance = 0.0;
    double finalWalletBalance = 0.0;
    double totalFees = 0.0;
    double totalFunding = 0.0;
    double totalLiquidationFees = 0.0;
    double maxStopRiskFraction = 0.0;
    double maxDrawdown = 0.0;
    std::size_t acceptedEntries = 0;
    std::size_t rejectedEntries = 0;
    std::size_t liquidationCount = 0;
    bool bankrupt = false;
    double bankruptcyDeficit = 0.0;
    std::vector<G40CrossMarginTrade> trades;
    std::vector<G40CrossMarginMinute> minutes;
};

class G40CrossMarginShortExecution {
public:
    G40CrossMarginResult run(
        const market::KlineSeries& tradeBars,
        const market::KlineSeries& markBars,
        const std::vector<SharedPortfolioEntryOrder>& orders,
        const std::vector<SharedPortfolioRegimePoint>& regimes,
        const std::vector<SharedPortfolioFundingPoint>& funding,
        const G40CrossMarginConfig& config,
        const std::vector<std::int64_t>& unavailableMarkOpenTimes = {}) const {
        G40CrossMarginResult out;
        out.initialWalletBalance = config.initialWalletBalance;
        out.maxStopRiskFraction = config.maxStopRiskFraction;
        out.finalWalletBalance = config.initialWalletBalance;
        const auto fail = [&](const std::string& why) {
            out.valid = false; out.error = why; return out;
        };
        const std::size_t n = tradeBars.candles.size();
        if (!tradeBars.isValid() || !markBars.isValid() ||
            tradeBars.interval != "1m" || markBars.interval != "1m" ||
            tradeBars.symbol != markBars.symbol || n == 0 ||
            markBars.candles.size() != n ||
            !std::isfinite(config.initialWalletBalance) ||
            config.initialWalletBalance <= 0.0 ||
            !std::isfinite(config.targetLeverage) || config.targetLeverage <= 1.0 ||
            !std::isfinite(config.maxStopRiskFraction) ||
            config.maxStopRiskFraction < 0.0 || config.maxStopRiskFraction > 1.0 ||
            !std::isfinite(config.takerFeeRate) || config.takerFeeRate < 0.0 ||
            config.takerFeeRate > 0.1 ||
            !std::isfinite(config.slippageBps) || config.slippageBps < 0.0 ||
            config.slippageBps >= 10000.0 ||
            !std::isfinite(config.liquidationFeeRate) ||
            config.liquidationFeeRate < 0.0 || config.liquidationFeeRate > 0.1)
            return fail("invalid_g40_cross_margin_input");
        std::vector<bool> markAvailable(n, true);
        for (std::size_t i = 0; i < unavailableMarkOpenTimes.size(); ++i) {
            const auto timestamp = unavailableMarkOpenTimes[i];
            if (i && timestamp <= unavailableMarkOpenTimes[i - 1])
                return fail("unordered_g40_mark_price_gap_manifest");
            const auto it = std::lower_bound(
                tradeBars.candles.begin(), tradeBars.candles.end(), timestamp,
                [](const market::Candle& candle, std::int64_t ts) {
                    return candle.openTimeMs < ts;
                });
            if (it == tradeBars.candles.end() || it->openTimeMs != timestamp)
                return fail("g40_mark_price_gap_outside_execution_window");
            markAvailable[static_cast<std::size_t>(
                std::distance(tradeBars.candles.begin(), it))] = false;
        }
        if (config.tierSchedules.empty()) {
            if (!validCrossMarginBrackets(config.brackets))
                return fail("invalid_g40_static_margin_tiers");
        } else {
            if (config.tierSchedules.front().effectiveFromMs >
                tradeBars.candles.front().openTimeMs)
                return fail("missing_g40_margin_tiers_at_window_start");
            for (std::size_t i = 0; i < config.tierSchedules.size(); ++i) {
                const auto& schedule = config.tierSchedules[i];
                if (schedule.effectiveFromMs <= 0 ||
                    !std::isfinite(schedule.liquidationFeeRate) ||
                    schedule.liquidationFeeRate < 0.0 ||
                    schedule.liquidationFeeRate > 0.1 ||
                    !validCrossMarginBrackets(schedule.brackets) ||
                    (i && schedule.effectiveFromMs <=
                          config.tierSchedules[i - 1].effectiveFromMs))
                    return fail("invalid_g40_dated_margin_tier_schedule");
            }
        }

        for (std::size_t i = 0; i < n; ++i) {
            const auto& t = tradeBars.candles[i];
            const auto& m = markBars.candles[i];
            if (t.openTimeMs != m.openTimeMs || t.closeTimeMs != m.closeTimeMs ||
                !std::isfinite(m.open) || !std::isfinite(m.high) ||
                !std::isfinite(m.low) || !std::isfinite(m.close) ||
                m.low <= 0.0 || m.high < m.low || m.open < m.low ||
                m.open > m.high || m.close < m.low || m.close > m.high)
                return fail("g40_mark_price_timeline_mismatch");
        }
        for (std::size_t i = 0; i < orders.size(); ++i) {
            const auto& o = orders[i];
            if (o.orderId == 0 || o.activationBar >= n ||
                o.sleeve != SharedPortfolioSleeve::Trend ||
                o.side != SharedPortfolioSide::Short ||
                o.kind != SharedPortfolioOrderKind::MarketAtOpen ||
                !std::isfinite(o.requestedQuantity) || o.requestedQuantity <= 0.0 ||
                !std::isfinite(o.stopPrice) || o.stopPrice <= 0.0 ||
                !std::isfinite(o.targetPrice) || o.targetPrice < 0.0 ||
                (i && (o.activationBar < orders[i - 1].activationBar ||
                 (o.activationBar == orders[i - 1].activationBar &&
                  o.orderId <= orders[i - 1].orderId))))
                return fail("g40_only_sorted_trend_short_market_orders_allowed");
        }
        for (std::size_t i = 0; i < regimes.size(); ++i)
            if (regimes[i].executionBar >= n ||
                (regimes[i].regime != market::Regime::Unknown &&
                 regimes[i].regime != market::Regime::Downtrend &&
                 regimes[i].regime != market::Regime::Uptrend &&
                 regimes[i].regime != market::Regime::Range) ||
                (i && regimes[i].executionBar <= regimes[i - 1].executionBar))
                return fail("invalid_g40_regime_schedule");
        for (std::size_t i = 0; i < funding.size(); ++i) {
            if (funding[i].timestampMs < tradeBars.candles.front().openTimeMs ||
                !std::isfinite(funding[i].markPrice) || funding[i].markPrice <= 0.0 ||
                !std::isfinite(funding[i].fundingRate) ||
                (i && funding[i].timestampMs <= funding[i - 1].timestampMs))
                return fail("invalid_g40_funding_schedule");
        }

        struct OpenTrade {
            G40CrossMarginTrade trade;
            double funding = 0.0;
            std::size_t marginScheduleIndex = std::numeric_limits<std::size_t>::max();
        };
        double wallet = config.initialWalletBalance;
        const double slip = config.slippageBps / 10000.0;
        std::size_t orderCursor = 0, regimeCursor = 0, fundingCursor = 0;
        market::Regime regime = market::Regime::Unknown;
        OpenTrade position;
        bool hasPosition = false;
        double peakEquity = wallet;
        const auto scheduleIndexAt = [&](std::int64_t timestampMs) {
            if (config.tierSchedules.empty())
                return std::numeric_limits<std::size_t>::max();
            const auto it = std::upper_bound(
                config.tierSchedules.begin(), config.tierSchedules.end(), timestampMs,
                [](std::int64_t ts, const G40MarginTierSchedule& schedule) {
                    return ts < schedule.effectiveFromMs;
                });
            return it == config.tierSchedules.begin()
                ? std::numeric_limits<std::size_t>::max()
                : static_cast<std::size_t>(std::distance(config.tierSchedules.begin(),
                                                         std::prev(it)));
        };
        const auto bracketsAt = [&](std::int64_t timestampMs)
                -> const std::vector<CrossMarginBracket>* {
            if (config.tierSchedules.empty()) return &config.brackets;
            const auto index = scheduleIndexAt(timestampMs);
            return index == std::numeric_limits<std::size_t>::max()
                ? nullptr : &config.tierSchedules[index].brackets;
        };
        const auto activeBracketsForPosition = [&]()
                -> const std::vector<CrossMarginBracket>* {
            if (config.tierSchedules.empty()) return &config.brackets;
            if (position.marginScheduleIndex >= config.tierSchedules.size())
                return nullptr;
            return &config.tierSchedules[position.marginScheduleIndex].brackets;
        };
        const auto activeLiquidationFeeForPosition = [&]() {
            if (config.tierSchedules.empty()) return config.liquidationFeeRate;
            if (position.marginScheduleIndex >= config.tierSchedules.size())
                return config.liquidationFeeRate;
            return config.tierSchedules[position.marginScheduleIndex].liquidationFeeRate;
        };
        const auto liquidationPriceForTiers = [&](double balance,
                double quantity, double entry,
                const std::vector<CrossMarginBracket>& brackets) {
            for (const auto& tier : brackets) {
                const double denominator = quantity *
                    (1.0 + tier.maintenanceMarginRate);
                const double candidate = (balance + quantity * entry +
                    tier.maintenanceAmount) / denominator;
                const double notional = quantity * candidate;
                if (candidate > 0.0 && notional >= tier.notionalFloor &&
                    (tier.notionalCap == 0.0 || notional < tier.notionalCap))
                    return candidate;
            }
            return -1.0;
        };
        const auto snapshotAt = [&](double mark) -> CrossMarginSnapshot {
            if (!hasPosition) return CrossMarginSnapshot{};
            const auto* activeBrackets = activeBracketsForPosition();
            if (!activeBrackets) return CrossMarginSnapshot{};
            CrossMarginAccount account;
            account.walletBalance = wallet;
            account.positions.push_back({position.trade.quantity,
                position.trade.entryPrice, mark, config.targetLeverage, true});
            auto snapshot = evaluateSingleShortCrossMargin(account, *activeBrackets);
            if (!snapshot.valid) return snapshot;
            snapshot.liquidationPrice = liquidationPriceForTiers(
                wallet, position.trade.quantity, position.trade.entryPrice,
                *activeBrackets);
            snapshot.liquidationTriggered =
                snapshot.marginBalance <= snapshot.maintenanceMargin;
            snapshot.valid = snapshot.liquidationPrice > 0.0 &&
                std::isfinite(snapshot.liquidationPrice);
            return snapshot;
        };
        const auto closeAt = [&](std::size_t bar, double rawPrice,
                                 const char* reason, bool liquidated) -> bool {
            if (!hasPosition || !std::isfinite(rawPrice) || rawPrice <= 0.0)
                return false;
            const double exit = rawPrice * (1.0 + slip);
            const double notional = position.trade.quantity * exit;
            const double exitFee = notional * config.takerFeeRate;
            position.trade.exitSlippageUsdt =
                position.trade.quantity * (exit - rawPrice);
            position.trade.totalSlippageUsdt =
                position.trade.entrySlippageUsdt + position.trade.exitSlippageUsdt;
            const double gross = position.trade.quantity *
                (position.trade.entryPrice - exit);
            const double walletBeforeClearance = wallet + gross - exitFee;
            // Binance's insurance-clearance fee is deducted from remaining
            // available assets; bankrupt positions do not pay this fee.
            const double liqFee = liquidated
                ? std::min(notional * activeLiquidationFeeForPosition(),
                           std::max(0.0, walletBeforeClearance)) : 0.0;
            wallet = walletBeforeClearance - liqFee;
            if (wallet < 0.0) {
                out.bankrupt = true;
                out.bankruptcyDeficit += -wallet;
                wallet = 0.0;
            }
            position.trade.exitBar = bar;
            position.trade.exitPrice = exit;
            position.trade.grossPnl = gross;
            position.trade.exitFee = exitFee;
            position.trade.liquidationFee = liqFee;
            position.trade.funding = position.funding;
            position.trade.netPnl = gross - position.trade.entryFee -
                exitFee - liqFee + position.funding;
            position.trade.exitReason = reason;
            out.totalFees += exitFee;
            out.totalLiquidationFees += liqFee;
            if (liquidated) ++out.liquidationCount;
            out.trades.push_back(position.trade);
            hasPosition = false;
            return std::isfinite(wallet) && wallet >= 0.0;
        };

        for (std::size_t bar = 0; bar < n; ++bar) {
            const auto& trade = tradeBars.candles[bar];
            const auto& mark = markBars.candles[bar];
            const bool markAvailableThisBar = markAvailable[bar];

            while (fundingCursor < funding.size() &&
                   funding[fundingCursor].timestampMs <= trade.openTimeMs) {
                const auto& f = funding[fundingCursor++];
                if (hasPosition && f.timestampMs >=
                    tradeBars.candles[position.trade.entryBar].openTimeMs) {
                    // Positive funding is paid by longs and received by shorts.
                    const double payment = position.trade.quantity *
                        f.markPrice * f.fundingRate;
                    wallet += payment;
                    position.funding += payment;
                    out.totalFunding += payment;
                }
            }

            if (hasPosition && !markAvailableThisBar)
                return fail("g40_missing_mark_price_while_position_open_at_" +
                            std::to_string(trade.openTimeMs));

            if (hasPosition && !config.tierSchedules.empty()) {
                for (std::size_t i = position.marginScheduleIndex + 1;
                     i < config.tierSchedules.size() &&
                     config.tierSchedules[i].effectiveFromMs <= trade.openTimeMs; ++i) {
                    if (config.tierSchedules[i].affectsExistingPositions)
                        position.marginScheduleIndex = i;
                }
            }

            if (hasPosition) {
                auto s = snapshotAt(mark.open);
                if (!s.valid) return fail("g40_invalid_cross_margin_open_snapshot");
                if (s.liquidationTriggered || mark.open >= s.liquidationPrice) {
                    if (!closeAt(bar, std::max(mark.open, s.liquidationPrice),
                                 "cross_margin_liquidation", true))
                        return fail("g40_wallet_depleted_on_liquidation");
                } else {
                    s = snapshotAt(mark.high);
                    if (!s.valid) return fail("g40_invalid_cross_margin_high_snapshot");
                    if (mark.high >= s.liquidationPrice) {
                        if (!closeAt(bar, s.liquidationPrice,
                                     "cross_margin_liquidation", true))
                            return fail("g40_wallet_depleted_on_liquidation");
                    }
                }
            }

            while (regimeCursor < regimes.size() &&
                   regimes[regimeCursor].executionBar == bar) {
                regime = regimes[regimeCursor++].regime;
                if (hasPosition && regime != market::Regime::Downtrend)
                    if (!closeAt(bar, trade.open, "trend_regime_handoff", false))
                        return fail("g40_wallet_depleted_on_regime_exit");
            }

            // Mark-price liquidation is evaluated before the traded-price
            // stop/target path below.
            {
                while (orderCursor < orders.size() &&
                       orders[orderCursor].activationBar == bar) {
                    const auto& o = orders[orderCursor++];
                    if (hasPosition) {
                        ++out.rejectedEntries;
                        continue;
                    }
                    if (regime != market::Regime::Downtrend) {
                        ++out.rejectedEntries;
                        continue;
                    }
                    const double raw = trade.open;
                    const double fill = raw * (1.0 - slip);
                    if (o.stopPrice <= fill ||
                        (o.targetPrice > 0.0 && o.targetPrice >= fill)) {
                        ++out.rejectedEntries;
                        continue;
                    }
                    auto sized = sizeCrossMarginEntry(
                        wallet, fill, config.targetLeverage, config.takerFeeRate);
                    if (!sized.valid || sized.quantity <= 0.0) {
                        ++out.rejectedEntries;
                        continue;
                    }
                    const double stopDistance = std::max(0.0, o.stopPrice - fill);
                    if (config.maxStopRiskFraction > 0.0 && stopDistance > 0.0) {
                        const double riskLimitedQuantity =
                            wallet * config.maxStopRiskFraction / stopDistance;
                        if (riskLimitedQuantity < sized.quantity) {
                            sized.quantity = riskLimitedQuantity;
                            sized.approvedNotional = sized.quantity * fill;
                            sized.initialMargin =
                                sized.approvedNotional / config.targetLeverage;
                            sized.entryFee =
                                sized.approvedNotional * config.takerFeeRate;
                            const double postFeeEquity = wallet - sized.entryFee;
                            sized.actualLeverage = postFeeEquity > 0.0
                                ? sized.approvedNotional / postFeeEquity : 0.0;
                            sized.valid = sized.quantity > 0.0 &&
                                sized.initialMargin + sized.entryFee <= wallet + 1e-8;
                        }
                    }
                    if (!sized.valid || sized.quantity <= 0.0) {
                        ++out.rejectedEntries;
                        continue;
                    }
                    position = OpenTrade{};
                    position.trade.orderId = o.orderId;
                    position.trade.entryBar = bar;
                    position.trade.quantity = sized.quantity;
                    position.trade.targetNotional = sized.targetNotional;
                    position.trade.approvedNotional = sized.approvedNotional;
                    position.trade.entryPrice = fill;
                    position.trade.stopPrice = o.stopPrice;
                    position.trade.stopRiskUsdt =
                        sized.quantity * stopDistance;
                    position.trade.entrySlippageUsdt =
                        sized.quantity * (raw - fill);
                    position.trade.targetPrice = o.targetPrice;
                    position.trade.initialMargin = sized.initialMargin;
                    position.trade.actualGrossLeverage = sized.actualLeverage;
                    position.trade.entryFee = sized.entryFee;
                    wallet -= sized.entryFee;
                    position.marginScheduleIndex = scheduleIndexAt(trade.openTimeMs);
                    const auto* activeBrackets = bracketsAt(trade.openTimeMs);
                    if (!activeBrackets)
                        return fail("g40_no_margin_tiers_at_entry");
                    position.trade.liquidationPriceAtEntry =
                        liquidationPriceForTiers(wallet, sized.quantity, fill,
                                                 *activeBrackets);
                    if (!(position.trade.liquidationPriceAtEntry > fill))
                        return fail("g40_entry_has_no_valid_liquidation_price");
                    out.totalFees += sized.entryFee;
                    ++out.acceptedEntries;
                    hasPosition = true;
                    break;
                }
            }

            if (hasPosition && !markAvailableThisBar)
                return fail("g40_entry_on_unavailable_mark_price_minute_at_" +
                            std::to_string(trade.openTimeMs));
            if (hasPosition) {
                // Mark-price liquidation always has priority over traded-price
                // stop/target checks when both are touched in the same 1m bar.
                const auto atOpen = snapshotAt(mark.open);
                if (!atOpen.valid) return fail("g40_invalid_post_entry_open_snapshot");
                if (mark.open >= atOpen.liquidationPrice) {
                    if (!closeAt(bar, mark.open,
                                 "cross_margin_liquidation", true))
                        return fail("g40_wallet_depleted_on_liquidation");
                } else {
                    const auto s = snapshotAt(mark.high);
                    if (!s.valid) return fail("g40_invalid_post_entry_mark_snapshot");
                    if (mark.high >= s.liquidationPrice) {
                        if (!closeAt(bar, s.liquidationPrice,
                                     "cross_margin_liquidation", true))
                            return fail("g40_wallet_depleted_on_liquidation");
                    } else {
                    // Stop and target are attached to the original G9 order.
                    // The active order values are retained separately below.
                    const bool stopHit = trade.open >= position.trade.stopPrice ||
                                         trade.high >= position.trade.stopPrice;
                    const bool targetHit = position.trade.targetPrice > 0.0 &&
                        (trade.open <= position.trade.targetPrice ||
                         trade.low <= position.trade.targetPrice);
                        if (stopHit || targetHit) {
                            const double rawExit = stopHit
                                ? std::max(trade.open, position.trade.stopPrice)
                                : std::min(trade.open, position.trade.targetPrice);
                            if (!closeAt(bar, rawExit,
                                stopHit ? "stop_loss" : "take_profit", false))
                                return fail("g40_wallet_depleted_on_trade_exit");
                        }
                    }
                }
            }

            G40CrossMarginMinute minute;
            minute.timestampMs = trade.closeTimeMs;
            minute.markPrice = markAvailableThisBar ? mark.close : 0.0;
            minute.markPriceAvailable = markAvailableThisBar;
            minute.walletBalance = wallet;
            minute.inPosition = hasPosition;
            if (hasPosition) {
                const auto s = snapshotAt(mark.close);
                if (!s.valid) return fail("g40_invalid_minute_snapshot");
                minute.marginBalance = s.marginBalance;
                minute.maintenanceMargin = s.maintenanceMargin;
                minute.availableBalance = s.availableBalance;
                minute.marginRatio = s.marginRatio;
                minute.liquidationPrice = s.liquidationPrice;
                minute.liquidationTriggered = s.liquidationTriggered;
            } else {
                minute.marginBalance = wallet;
                minute.availableBalance = wallet;
            }
            out.minutes.push_back(minute);
            const double equity = hasPosition
                ? wallet + position.trade.quantity *
                    (position.trade.entryPrice - mark.close) : wallet;
            peakEquity = std::max(peakEquity, equity);
            if (peakEquity > 0.0)
                out.maxDrawdown = std::max(out.maxDrawdown,
                    (peakEquity - equity) / peakEquity);
        }

        if (hasPosition) {
            if (!closeAt(n - 1, tradeBars.candles.back().close, "end_of_data", false))
                return fail("g40_wallet_depleted_at_end_of_data");
            auto& finalMinute = out.minutes.back();
            finalMinute.walletBalance = wallet;
            finalMinute.marginBalance = wallet;
            finalMinute.maintenanceMargin = 0.0;
            finalMinute.availableBalance = wallet;
            finalMinute.marginRatio = 0.0;
            finalMinute.liquidationPrice = 0.0;
            finalMinute.inPosition = false;
            finalMinute.liquidationTriggered = false;
        }
        peakEquity = std::max(peakEquity, config.initialWalletBalance);
        if (peakEquity > 0.0)
            out.maxDrawdown = std::max(out.maxDrawdown,
                (peakEquity - wallet) / peakEquity);
        out.finalWalletBalance = wallet;
        out.valid = std::isfinite(wallet) && wallet >= 0.0 &&
            std::isfinite(out.maxDrawdown);
        if (!out.valid) out.error = "g40_non_finite_result";
        return out;
    }
};

} // namespace research
