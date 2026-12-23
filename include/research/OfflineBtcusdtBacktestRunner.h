#pragma once

#include "exchange/KlineCsvCache.h"
#include "market/SentimentIndex.h"
#include "research/RegimeStrategyBacktest.h"
#include "research/RegimeWalkForwardBacktest.h"
#include "research/DynamicRangeGridWalkForwardBacktest.h"
#include "research/SharedRegimeGridTournamentBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>

namespace research {

class OfflineBtcusdtBacktestRunner {
    static const char* setupName(BacktestSetup v) {
        switch (v) {
        case BacktestSetup::TrendCombined: return "trend_combined";
        case BacktestSetup::TrendPullback: return "trend_pullback";
        case BacktestSetup::TrendBreakout: return "trend_breakout";
        case BacktestSetup::RangeMeanReversion: return "range_mean_reversion";
        default: return "unknown";
        }
    }
    static const char* regimeName(market::Regime v) {
        switch (v) {
        case market::Regime::Uptrend: return "uptrend";
        case market::Regime::Downtrend: return "downtrend";
        case market::Regime::Range: return "range";
        default: return "unknown";
        }
    }
    static const char* sideName(TradeSide v) {
        return v == TradeSide::Long ? "long" : v == TradeSide::Short ? "short" : "flat";
    }

    struct CalendarPeriodStats {
        std::size_t trades = 0;
        std::size_t wins = 0;
        double gross = 0.0;
        double fees = 0.0;
        double funding = 0.0;
        double net = 0.0;
        double winningNet = 0.0;
        double losingNet = 0.0;
        double startEquity = 0.0;
        double endEquity = 0.0;
        double peakEquity = 0.0;
        double maxDrawdown = 0.0;
        bool initialized = false;
    };

    static bool calendarParts(std::int64_t timestampMs, int& year, int& quarter) {
        const std::time_t seconds = static_cast<std::time_t>(timestampMs / 1000);
        std::tm utc{};
#if defined(_WIN32)
        if (gmtime_s(&utc, &seconds) != 0) return false;
#else
        if (gmtime_r(&seconds, &utc) == nullptr) return false;
#endif
        year = utc.tm_year + 1900;
        quarter = utc.tm_mon / 3 + 1;
        return true;
    }

    static void updatePeriod(CalendarPeriodStats& stats,
                             const RegimeBacktestTrade& trade,
                             double equityBefore) {
        if (!stats.initialized) {
            stats.initialized = true;
            stats.startEquity = equityBefore;
            stats.peakEquity = equityBefore;
        }
        ++stats.trades;
        stats.gross += trade.grossPnl;
        stats.fees += trade.fees;
        stats.funding += trade.funding;
        stats.net += trade.netPnl;
        if (trade.netPnl > 0.0) {
            ++stats.wins;
            stats.winningNet += trade.netPnl;
        } else if (trade.netPnl < 0.0) {
            stats.losingNet += -trade.netPnl;
        }
        stats.endEquity = equityBefore + trade.netPnl;
        stats.peakEquity = std::max(stats.peakEquity, stats.endEquity);
        if (stats.peakEquity > 0.0) {
            stats.maxDrawdown = std::max(
                stats.maxDrawdown,
                (stats.peakEquity - stats.endEquity) / stats.peakEquity);
        }
    }

    static bool writeCalendarBreakdown(const std::string& file,
                                       const RegimeBacktestResult& result,
                                       const market::KlineSeries& bars) {
        std::ofstream out(file);
        if (!out) return false;
        out << "period_type,period,trades,start_equity_usdt,end_equity_usdt,return_pct,gross_pnl_usdt,fees_usdt,funding_usdt,net_pnl_usdt,win_rate_pct,profit_factor,max_drawdown_pct\n";
        out << std::setprecision(12);
        std::vector<const RegimeBacktestTrade*> ordered;
        ordered.reserve(result.ledger.size());
        for (const auto& trade : result.ledger) {
            if (trade.exitBar >= bars.candles.size()) return false;
            ordered.push_back(&trade);
        }
        std::sort(ordered.begin(), ordered.end(),
                  [](const auto* lhs, const auto* rhs) {
                      return lhs->exitBar < rhs->exitBar;
                  });
        std::map<int, CalendarPeriodStats> years;
        std::map<std::string, CalendarPeriodStats> quarters;
        double equity = result.initialEquity;
        for (const auto* trade : ordered) {
            int year = 0;
            int quarter = 0;
            if (!calendarParts(bars.candles[trade->exitBar].closeTimeMs, year, quarter))
                return false;
            updatePeriod(years[year], *trade, equity);
            const std::string quarterKey = std::to_string(year) + "-Q" +
                                            std::to_string(quarter);
            updatePeriod(quarters[quarterKey], *trade, equity);
            equity += trade->netPnl;
        }
        const auto writeRow = [&out](const char* type, const std::string& period,
                                     const CalendarPeriodStats& stats) {
            const double returnPct = stats.startEquity > 0.0
                ? (stats.endEquity / stats.startEquity - 1.0) * 100.0 : 0.0;
            const double winRatePct = stats.trades > 0
                ? static_cast<double>(stats.wins) / stats.trades * 100.0 : 0.0;
            const double profitFactor = stats.losingNet > 0.0
                ? stats.winningNet / stats.losingNet
                : (stats.winningNet > 0.0 ? std::numeric_limits<double>::infinity() : 0.0);
            out << type << ',' << period << ',' << stats.trades << ','
                << stats.startEquity << ',' << stats.endEquity << ','
                << returnPct << ',' << stats.gross << ',' << stats.fees << ','
                << stats.funding << ',' << stats.net << ',' << winRatePct << ','
                << profitFactor << ',' << stats.maxDrawdown * 100.0 << '\n';
        };
        for (const auto& item : years) writeRow("year", std::to_string(item.first), item.second);
        for (const auto& item : quarters) writeRow("quarter", item.first, item.second);
        return static_cast<bool>(out);
    }

    static bool writeWalkForwardLedger(const std::string& file, const char* group,
                                       const RegimeWalkForwardResult& result,
                                       const market::KlineSeries& bars) {
        std::ofstream out(file);
        if (!out) return false;
        out << "group,fold,train_start_ms,train_end_ms,test_start_ms,test_end_ms,selected_candidate,train_return_pct,train_max_drawdown_pct,test_start_equity_usdt,test_end_equity_usdt,test_return_pct,test_max_drawdown_pct,test_trades,test_fees_usdt,test_funding_usdt\n";
        out << std::setprecision(12);
        for (std::size_t i = 0; i < result.ledger.size(); ++i) {
            const auto& fold = result.ledger[i];
            if (fold.trainStart >= bars.candles.size() ||
                fold.trainEnd == 0 || fold.trainEnd > bars.candles.size() ||
                fold.testStart >= bars.candles.size() ||
                fold.testEnd == 0 || fold.testEnd > bars.candles.size())
                return false;
            out << group << ',' << i + 1 << ','
                << bars.candles[fold.trainStart].openTimeMs << ','
                << bars.candles[fold.trainEnd - 1].closeTimeMs << ','
                << bars.candles[fold.testStart].openTimeMs << ','
                << bars.candles[fold.testEnd - 1].closeTimeMs << ','
                << fold.selectedCandidate << ','
                << fold.trainReturn * 100.0 << ','
                << fold.trainMaxDrawdown * 100.0 << ','
                << fold.testStartEquity << ',' << fold.testEndEquity << ','
                << fold.testReturn * 100.0 << ','
                << fold.testMaxDrawdown * 100.0 << ','
                << fold.testTrades << ',' << fold.testFees << ','
                << fold.testFunding << '\n';
        }
        return static_cast<bool>(out);
    }


    // Each row records only information available at the closed H1 decision time.
    static bool writeWalkForwardTransitionLedger(
        const std::string& file, const char* group,
        const RegimeWalkForwardResult& result) {
        std::ofstream out(file);
        if (!out) return false;
        out << "group,fold,h1_close_time_ms,previous_regime,strongest_regime,candidate_regime,current_regime,previous_score,strongest_score,uptrend_score,downtrend_score,range_score,h1_uptrend_score,h1_downtrend_score,h1_range_score,h4_uptrend_score,h4_downtrend_score,h4_range_score,h4_context,ema_long_slope,ema_spread,range_efficiency,atr_percent,adx_proxy,structure_direction,consecutive_bars,cooldown_remaining,changed,reason\n";
        out << std::setprecision(12);
        for (std::size_t foldIndex = 0; foldIndex < result.ledger.size(); ++foldIndex) {
            const auto& fold = result.ledger[foldIndex];
            for (const auto& event : fold.testTransitionEvents) {
                out << group << ',' << foldIndex + 1 << ',' << event.closeTimeMs << ','
                    << regimeName(event.previous) << ','
                    << regimeName(event.strongest) << ','
                    << regimeName(event.candidate) << ','
                    << regimeName(event.current) << ','
                    << event.previousScore << ',' << event.strongestScore << ','
                    << event.uptrendScore << ',' << event.downtrendScore << ',' << event.rangeScore << ','
                    << event.h1UptrendScore << ',' << event.h1DowntrendScore << ',' << event.h1RangeScore << ','
                    << event.h4UptrendScore << ',' << event.h4DowntrendScore << ',' << event.h4RangeScore << ','
                    << regimeName(event.h4Context) << ',' << event.emaLongSlope << ','
                    << event.emaSpread << ',' << event.rangeEfficiency << ','
                    << event.atrPercent << ',' << event.adxProxy << ','
                    << event.structureDirection << ',' << event.consecutiveBars << ','
                    << event.cooldownRemaining << ',' << (event.changed ? 1 : 0) << ','
                    << event.reason << '\n';
            }
        }
        return static_cast<bool>(out);
    }

    static bool writeWalkForwardTradeLedger(const std::string& file, const char* group,
                                            const RegimeWalkForwardResult& result,
                                            const market::KlineSeries& bars) {
        std::ofstream out(file);
        if (!out) return false;
        out << "group,fold,test_start_ms,test_end_ms,entry_time_ms,exit_time_ms,setup,regime,side,quantity,gross_pnl,fees,funding,net_pnl,exit_reason,sentiment_score,sentiment_available,sentiment_band,trend_strength,volatility_band,selected_candidate,mae_price,mfe_price,mae_r,mfe_r,regime_changes_while_open,regime_path,intrabar_barrier_exit,initial_stop_price,initial_target_price,initial_reward_risk,signal_close,strategy_atr,rsi,bb_lower,bb_middle,bb_upper,previous_lower_band,previous_upper_band,stop_distance_atr,target_distance_atr,range_efficiency,atr_percent,adx_proxy,ema_long_slope,structure_direction,matrix_reason\n";
        out << std::setprecision(12);
        for (std::size_t f = 0; f < result.ledger.size(); ++f) {
            const auto& fold = result.ledger[f];
            if (fold.testStart >= bars.candles.size() || fold.testEnd == 0 ||
                fold.testEnd > bars.candles.size()) return false;
            const auto testStartMs = bars.candles[fold.testStart].openTimeMs;
            const auto testEndMs = bars.candles[fold.testEnd - 1].closeTimeMs;
            for (const auto& trade : fold.testLedger) {
                if (trade.entryBar >= bars.candles.size() ||
                    trade.exitBar >= bars.candles.size() ||
                    trade.entryBar > trade.exitBar ||
                    trade.exitBar >= fold.testRegimes.size()) return false;

                // MAE/MFE use the OHLC envelope from entry through exit. For a
                // regime-transition exit at the bar open, exclude that exit bar
                // because the position is already closed before its range forms.
                const bool regimeOpenExit = trade.exitReason == "regime_transition";
                const std::size_t excursionEnd = regimeOpenExit && trade.exitBar > trade.entryBar
                    ? trade.exitBar - 1 : trade.exitBar;
                double mae = 0.0;
                double mfe = 0.0;
                for (std::size_t barIndex = trade.entryBar;
                     barIndex <= excursionEnd; ++barIndex) {
                    const auto& candle = bars.candles[barIndex];
                    const double favorable = trade.side == TradeSide::Long
                        ? candle.high - trade.entryPrice : trade.entryPrice - candle.low;
                    const double adverse = trade.side == TradeSide::Long
                        ? trade.entryPrice - candle.low : candle.high - trade.entryPrice;
                    mfe = std::max(mfe, favorable);
                    mae = std::max(mae, adverse);
                }
                mae = std::max(0.0, mae);
                mfe = std::max(0.0, mfe);
                const double initialRisk = std::abs(
                    trade.entryPrice - trade.decision.initialStopPrice);
                const double maeR = initialRisk > 0.0 ? mae / initialRisk : 0.0;
                const double mfeR = initialRisk > 0.0 ? mfe / initialRisk : 0.0;

                std::string regimePath;
                std::size_t regimeChanges = 0;
                auto previous = fold.testRegimes[trade.entryBar];
                regimePath = regimeName(previous);
                // Regime labels are candle-close outputs. Never attribute the
                // exit candle's final label to a position already closed intrabar.
                const std::size_t regimePathEnd = trade.exitBar > trade.entryBar
                    ? trade.exitBar - 1 : trade.entryBar;
                for (std::size_t barIndex = trade.entryBar + 1;
                     barIndex <= regimePathEnd; ++barIndex) {
                    const auto current = fold.testRegimes[barIndex];
                    if (current != previous) {
                        ++regimeChanges;
                        regimePath += ">";
                        regimePath += regimeName(current);
                        previous = current;
                    }
                }
                // This flag means an intrabar stop/target barrier exit, not
                // that both barriers were touched or that fill ordering is ambiguous.
                const bool intrabarBarrierExit = trade.exitReason == "stop_loss" ||
                    trade.exitReason == "take_profit";

                out << group << ',' << f + 1 << ',' << testStartMs << ',' << testEndMs << ','
                    << bars.candles[trade.entryBar].openTimeMs << ','
                    << bars.candles[trade.exitBar].closeTimeMs << ','
                    << setupName(trade.setup) << ',' << regimeName(trade.regime) << ','
                    << sideName(trade.side) << ',' << trade.quantity << ','
                    << trade.grossPnl << ',' << trade.fees << ',' << trade.funding << ','
                    << trade.netPnl << ',' << trade.exitReason << ','
                    << trade.decision.sentimentScore << ','
                    << (trade.decision.sentimentAvailable ? 1 : 0) << ','
                    << trade.decision.sentimentBand << ','
                    << trade.decision.trendStrength << ','
                    << trade.decision.volatilityBand << ','
                    << fold.selectedCandidate << ','
                    << mae << ',' << mfe << ',' << maeR << ',' << mfeR << ','
                    << regimeChanges << ',' << regimePath << ','
                    << (intrabarBarrierExit ? 1 : 0) << ','
                    << trade.decision.initialStopPrice << ','
                    << trade.decision.initialTargetPrice << ','
                    << trade.decision.initialRewardRisk << ','
                    << trade.decision.strategySignalClose << ','
                    << trade.decision.strategyAtr << ','
                    << trade.decision.rsi << ','
                    << trade.decision.bbLower << ',' << trade.decision.bbMiddle << ','
                    << trade.decision.bbUpper << ','
                    << trade.decision.previousLowerBand << ','
                    << trade.decision.previousUpperBand << ','
                    << trade.decision.stopDistanceAtr << ','
                    << trade.decision.targetDistanceAtr << ','
                    << trade.decision.rangeEfficiency << ','
                    << trade.decision.atrPercent << ','
                    << trade.decision.adxProxy << ','
                    << trade.decision.emaLongSlope << ','
                    << trade.decision.structureDirection << ','
                    << trade.decision.matrixReason;
                out.put('\n');
            }
        }
        return static_cast<bool>(out);
    }

    static bool writeWalkForwardExitFollowthroughLedger(
        const std::string& file, const char* group,
        const RegimeWalkForwardResult& result,
        const market::KlineSeries& bars) {
        std::ofstream out(file);
        if (!out) return false;
        out << "group,fold,exit_fill_time_ms,exit_bar_open_time_ms,exit_bar_close_time_ms,exit_reason,regime,side,exit_price,net_pnl"
               ",post_exit_1h_direction_return_pct,post_exit_1h_max_favorable_pct,post_exit_1h_max_adverse_pct"
               ",post_exit_2h_direction_return_pct,post_exit_2h_max_favorable_pct,post_exit_2h_max_adverse_pct"
               ",post_exit_4h_direction_return_pct,post_exit_4h_max_favorable_pct,post_exit_4h_max_adverse_pct"
               ",post_exit_8h_direction_return_pct,post_exit_8h_max_favorable_pct,post_exit_8h_max_adverse_pct"
               ",post_exit_24h_direction_return_pct,post_exit_24h_max_favorable_pct,post_exit_24h_max_adverse_pct\n";
        out << std::setprecision(12);
        const std::size_t horizons[] = {4U, 8U, 16U, 32U, 96U};
        for (std::size_t foldIndex = 0; foldIndex < result.ledger.size(); ++foldIndex) {
            const auto& fold = result.ledger[foldIndex];
            if (fold.testEnd > bars.candles.size()) return false;
            for (const auto& trade : fold.testLedger) {
                if (trade.exitReason != "regime_transition") continue;
                if (trade.exitBar >= fold.testEnd || trade.exitBar >= bars.candles.size() ||
                    !std::isfinite(trade.exitPrice) || trade.exitPrice <= 0.0)
                    return false;
                const auto& exitBar = bars.candles[trade.exitBar];
                out << group << ',' << foldIndex + 1 << ',' << exitBar.closeTimeMs << ','
                    << exitBar.openTimeMs << ',' << exitBar.closeTimeMs << ','
                    << trade.exitReason << ',' << regimeName(trade.regime) << ','
                    << sideName(trade.side) << ',' << trade.exitPrice << ',' << trade.netPnl;
                for (const auto horizonBars : horizons) {
                    const auto firstPostExitBar = trade.exitBar + 1;
                    if (firstPostExitBar > fold.testEnd ||
                        horizonBars > fold.testEnd - firstPostExitBar) {
                        out << ",NA,NA,NA";
                        continue;
                    }
                    const auto end = firstPostExitBar + horizonBars;
                    double highest = bars.candles[firstPostExitBar].high;
                    double lowest = bars.candles[firstPostExitBar].low;
                    for (std::size_t barIndex = firstPostExitBar + 1;
                         barIndex < end; ++barIndex) {
                        highest = std::max(highest, bars.candles[barIndex].high);
                        lowest = std::min(lowest, bars.candles[barIndex].low);
                    }
                    const auto& last = bars.candles[end - 1];
                    const double direction = trade.side == TradeSide::Long ? 1.0 : -1.0;
                    const double directionalReturn =
                        direction * (last.close - trade.exitPrice) / trade.exitPrice * 100.0;
                    const double favorable = trade.side == TradeSide::Long
                        ? highest - trade.exitPrice : trade.exitPrice - lowest;
                    const double adverse = trade.side == TradeSide::Long
                        ? trade.exitPrice - lowest : highest - trade.exitPrice;
                    out << ',' << directionalReturn << ','
                        << std::max(0.0, favorable) / trade.exitPrice * 100.0 << ','
                        << std::max(0.0, adverse) / trade.exitPrice * 100.0;
                }
                out << '\n';
            }
        }
        return static_cast<bool>(out);
    }

    static bool writeLedger(const std::string& file, const char* group,
                            const RegimeBacktestResult& result, const market::KlineSeries& bars) {
        std::ofstream out(file);
        if (!out) return false;
        out << "group,trade_id,entry_time_ms,exit_time_ms,entry_bar,exit_bar,setup,regime,side,quantity,risk_multiplier,entry_price,exit_price,gross_pnl,fees,funding,net_pnl,exit_reason,holding_bars,decision_available,matrix_enabled,ema_fast,ema_slow,ema_long,ema_long_slope,adx_proxy,atr_percent,range_efficiency,structure_direction,sentiment_score,sentiment_available,trend_strength,volatility_band,sentiment_band,matrix_setup,matrix_reason,initial_stop_price,initial_target_price,initial_reward_risk,sentiment_observed_at_ms,strategy_signal_close,strategy_atr,trend_ema,h1_fast_ema,h1_slow_ema,h4_fast_ema,h4_slow_ema,prior_high,prior_low,swing_low,swing_high,breakout_distance_atr,rsi,bb_lower,bb_middle,bb_upper,previous_lower_band,previous_upper_band,stop_distance_atr,target_distance_atr,pullback_detected,breakout_confirmed,band_reentry\n";
        out << std::setprecision(12);
        for (std::size_t i = 0; i < result.ledger.size(); ++i) {
            const auto& t = result.ledger[i];
            if (t.entryBar >= bars.candles.size() || t.exitBar >= bars.candles.size()) return false;
            out << group << ',' << i + 1 << ',' << bars.candles[t.entryBar].openTimeMs << ','
                << bars.candles[t.exitBar].closeTimeMs << ',' << t.entryBar << ',' << t.exitBar << ','
                << setupName(t.setup) << ',' << regimeName(t.regime) << ',' << sideName(t.side) << ','
                << t.quantity << ',' << t.riskMultiplier << ',' << t.entryPrice << ',' << t.exitPrice << ',' << t.grossPnl << ','
                << t.fees << ',' << t.funding << ',' << t.netPnl << ',' << t.exitReason << ','
                << (t.exitBar - t.entryBar + 1) << ','
                << (t.decision.available ? 1 : 0) << ','
                << (t.decision.matrixEnabled ? 1 : 0) << ','
                << t.decision.emaFast << ',' << t.decision.emaSlow << ','
                << t.decision.emaLong << ',' << t.decision.emaLongSlope << ','
                << t.decision.adxProxy << ',' << t.decision.atrPercent << ','
                << t.decision.rangeEfficiency << ',' << t.decision.structureDirection << ','
                << t.decision.sentimentScore << ',' << (t.decision.sentimentAvailable ? 1 : 0) << ','
                << t.decision.trendStrength << ',' << t.decision.volatilityBand << ','
                << t.decision.sentimentBand << ',' << t.decision.matrixSetup << ','
                << t.decision.matrixReason << ',' << t.decision.initialStopPrice << ','
                << t.decision.initialTargetPrice << ',' << t.decision.initialRewardRisk << ','
                << t.decision.sentimentObservedAtMs << ','
                << t.decision.strategySignalClose << ',' << t.decision.strategyAtr << ','
                << t.decision.trendEma << ',' << t.decision.h1FastEma << ','
                << t.decision.h1SlowEma << ',' << t.decision.h4FastEma << ','
                << t.decision.h4SlowEma << ',' << t.decision.priorHigh << ','
                << t.decision.priorLow << ',' << t.decision.swingLow << ','
                << t.decision.swingHigh << ',' << t.decision.breakoutDistanceAtr << ','
                << t.decision.rsi << ',' << t.decision.bbLower << ','
                << t.decision.bbMiddle << ',' << t.decision.bbUpper << ','
                << t.decision.previousLowerBand << ',' << t.decision.previousUpperBand << ','
                << t.decision.stopDistanceAtr << ',' << t.decision.targetDistanceAtr << ','
                << (t.decision.pullbackDetected ? 1 : 0) << ','
                << (t.decision.breakoutConfirmed ? 1 : 0) << ','
                << (t.decision.bandReentry ? 1 : 0) << '\n';
        }
        return out.good();
    }

    static const char* dynamicGridEventName(RangeGridEventType type) {
        switch (type) {
        case RangeGridEventType::OrderPlaced: return "order_placed";
        case RangeGridEventType::OrderFilled: return "order_filled";
        case RangeGridEventType::OrderCancelled: return "order_cancelled";
        case RangeGridEventType::OrderRejected: return "order_rejected";
        case RangeGridEventType::OrderBlocked: return "order_blocked";
        case RangeGridEventType::OrderRearmed: return "order_rearmed";
        case RangeGridEventType::StopLoss: return "stop_loss";
        case RangeGridEventType::TakeProfit: return "take_profit";
        case RangeGridEventType::RegimeUnwind: return "regime_unwind";
        case RangeGridEventType::EndOfDataUnwind: return "end_of_data_unwind";
        case RangeGridEventType::FundingPayment: return "funding_payment";
        }
        return "unknown";
    }

    static bool writeDynamicGridWalkForwardLedger(
        const std::string& file, const char* group,
        const DynamicRangeGridWalkForwardResult& result,
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15) {
        std::ofstream out(file);
        if (!out) return false;
        out << "group,fold,test_start_ms,test_end_ms,start_equity_usdt,end_equity_usdt,return_pct,fees_usdt,funding_usdt,fills,cancelled_orders,rejected_orders,stop_exits,target_exits,regime_unwinds,event_type,event_time_ms,global_minute_bar_index,fold_minute_bar_index,side,price,quantity,fee_usdt,funding_usdt_event,net_pnl_usdt,reason\n";
        out << std::setprecision(12);
        for (std::size_t i = 0; i < result.ledger.size(); ++i) {
            const auto& fold = result.ledger[i];
            if (fold.testStart >= fold.testEnd || fold.testEnd > m15.candles.size())
                return false;
            const auto startMs = m15.candles[fold.testStart].openTimeMs;
            const auto endMs = m15.candles[fold.testEnd - 1].closeTimeMs;
            if (fold.startEquity <= 0.0 || !std::isfinite(fold.endEquity))
                return false;
            const auto minuteBegin = std::lower_bound(
                minuteBars.candles.begin(), minuteBars.candles.end(), startMs,
                [](const market::Candle& candle, std::int64_t time) {
                    return candle.openTimeMs < time;
                });
            const auto minuteEnd = std::upper_bound(
                minuteBegin, minuteBars.candles.end(), endMs,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.closeTimeMs;
                });
            const auto foldMinuteCount = static_cast<std::size_t>(
                std::distance(minuteBegin, minuteEnd));
            const auto globalMinuteOffset = static_cast<std::size_t>(
                std::distance(minuteBars.candles.begin(), minuteBegin));
            if (foldMinuteCount == 0) return false;
            if (fold.ledger.empty()) {
                out << group << ',' << i + 1 << ',' << startMs << ',' << endMs << ','
                    << fold.startEquity << ',' << fold.endEquity << ','
                    << fold.netReturn * 100.0 << ',' << fold.fees << ',' << fold.funding << ','
                    << fold.fills << ',' << fold.cancelledOrders << ',' << fold.rejectedOrders << ','
                    << fold.stopExits << ',' << fold.targetExits << ',' << fold.regimeUnwinds
                    << ",fold_summary,,,,,,,,,,no_events\n";
                continue;
            }
            for (const auto& event : fold.ledger) {
                if (event.barIndex >= foldMinuteCount) return false;
                const auto globalBarIndex = globalMinuteOffset + event.barIndex;
                const auto& eventBar = minuteBars.candles[globalBarIndex];
                if (event.timestampMs < eventBar.openTimeMs ||
                    event.timestampMs > eventBar.closeTimeMs)
                    return false;
                out << group << ',' << i + 1 << ',' << startMs << ',' << endMs << ','
                    << fold.startEquity << ',' << fold.endEquity << ','
                    << fold.netReturn * 100.0 << ',' << fold.fees << ',' << fold.funding << ','
                    << fold.fills << ',' << fold.cancelledOrders << ',' << fold.rejectedOrders << ','
                    << fold.stopExits << ',' << fold.targetExits << ',' << fold.regimeUnwinds << ','
                    << dynamicGridEventName(event.type) << ',' << event.timestampMs << ','
                    << globalBarIndex << ',' << event.barIndex << ','
                    << (event.isLong ? "long" : "short") << ','
                    << event.price << ',' << event.quantity << ',' << event.fee << ','
                    << event.funding << ',' << event.netPnl << ',' << event.reason << '\n';
            }
        }
        return static_cast<bool>(out);
    }

public:
    static int run(std::int64_t startMs, std::int64_t requestedEndMs,
                   const std::string& directory, bool sharedTournamentOnly = false,
                   bool g35ForwardHoldout = false) {
        const auto path = [&](const char* name) {
            return (std::filesystem::path(directory) / name).string();
        };
        market::KlineSeries m1, m15, h1, h4;
        std::string error;
        if (sharedTournamentOnly &&
            !std::filesystem::exists(path("BTCUSDT_1m.csv"))) {
            std::cerr << "[FAIL] missing local 1m cache; first run "
                      << "bash scripts/materialize_btcusdt_1m_cache.sh\n";
            return 3;
        }
        if (sharedTournamentOnly &&
            !std::filesystem::exists(path("daily_sentiment_factors.csv"))) {
            std::cerr << "[FAIL] missing local sentiment factors; first run "
                      << "bash scripts/materialize_btcusdt_1m_cache.sh\n";
            return 11;
        }
        if (!exchange::KlineCsvCache::load(path("BTCUSDT_1m.csv"), m1, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_15m.csv"), m15, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_1h.csv"), h1, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_4h.csv"), h4, &error)) {
            std::cerr << "[FAIL] local kline cache: " << error << "\n";
            return 3;
        }
        if (m1.symbol != "BTCUSDT" || m1.interval != "1m" ||
            m15.symbol != "BTCUSDT" || h1.symbol != "BTCUSDT" ||
            h4.symbol != "BTCUSDT") {
            std::cerr << "[FAIL] local cache symbol/interval mismatch\n";
            return 3;
        }

        std::ifstream input(path("funding_events.csv"));
        std::string line;
        if (!input || !std::getline(input, line)) {
            std::cerr << "[FAIL] local funding CSV missing or invalid header\n";
            return 4;
        }
        // Python csv.writer uses CRLF by default; strip the CR left by getline.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != "timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms") {
            std::cerr << "[FAIL] local funding CSV missing or invalid header\n";
            return 4;
        }
        std::vector<FundingEvent> allFunding;
        std::int64_t maxOffsetMs = 0;
        std::size_t fundingEventsAlignedToMinuteOpen = 0;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> fields;
            std::size_t begin = 0;
            for (;;) {
                const auto comma = line.find(',', begin);
                fields.push_back(line.substr(begin, comma == std::string::npos ? comma : comma - begin));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
            if (fields.size() != 5) return 4;
            try {
                const auto ts = std::stoll(fields[0]);
                const auto sourceTs = std::stoll(fields[1]);
                const auto mark = std::stod(fields[2]);
                const auto rate = std::stod(fields[3]);
                const auto offset = std::stoll(fields[4]);
                const auto minuteOpenTs = ts - (ts % 60000);
                // Funding timestamps can occur a few milliseconds after the
                // 1m candle open. The simulator is minute-granular, so map the
                // settlement into its containing minute. The normalized archive
                // must prove that its mark-price source is that exact 1m open.
                if (ts <= 0 || sourceTs <= 0 || ts < sourceTs ||
                    ts - sourceTs != offset || offset < 0 || offset > 120000 ||
                    sourceTs != minuteOpenTs || ts - minuteOpenTs >= 60000 ||
                    !std::isfinite(mark) || mark <= 0 || !std::isfinite(rate)) return 4;
                maxOffsetMs = std::max<std::int64_t>(maxOffsetMs, static_cast<std::int64_t>(offset));
                if (ts != minuteOpenTs) ++fundingEventsAlignedToMinuteOpen;
                allFunding.push_back({minuteOpenTs, mark, rate});
            } catch (...) { return 4; }
        }
        if (allFunding.empty() || !std::is_sorted(allFunding.begin(), allFunding.end(),
            [](const FundingEvent& a, const FundingEvent& b) {
                return a.timestampMs < b.timestampMs;
            })) {
            std::cerr << "[FAIL] funding events empty or unordered\n";
            return 4;
        }

        std::cout << "funding_events_aligned_to_1m_open="
                  << fundingEventsAlignedToMinuteOpen
                  << " (settlement timestamps mapped to containing 1m candle)\\n";

        std::ifstream sentimentInput(path("daily_sentiment_factors.csv"));
        if (!sentimentInput || !std::getline(sentimentInput, line)) {
            std::cerr << "[FAIL] daily sentiment factor CSV missing or invalid header\n";
            return 11;
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != "observed_at_ms,momentum_30d,momentum_90d,drawdown_30d,downside_vol_30d,taker_buy_ratio,funding_rate_mean,funding_events") {
            std::cerr << "[FAIL] daily sentiment factor CSV header mismatch\n";
            return 11;
        }
        std::vector<market::SentimentFactors> sentimentFactors;
        while (std::getline(sentimentInput, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> fields;
            std::size_t begin = 0;
            for (;;) {
                const auto comma = line.find(',', begin);
                fields.push_back(line.substr(begin, comma == std::string::npos ? comma : comma - begin));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
            if (fields.size() != 8) return 11;
            try {
                market::SentimentFactors factor;
                factor.observedAtMs = std::stoll(fields[0]);
                factor.momentum30d = std::stod(fields[1]);
                factor.momentum90d = std::stod(fields[2]);
                factor.drawdown30d = std::stod(fields[3]);
                factor.downsideVol30d = std::stod(fields[4]);
                factor.takerBuyRatio = std::stod(fields[5]);
                factor.fundingRate = std::stod(fields[6]);
                const auto eventCount = std::stoll(fields[7]);
                if (factor.observedAtMs <= 0 || eventCount <= 0 ||
                    !std::isfinite(factor.momentum30d) ||
                    !std::isfinite(factor.momentum90d) ||
                    !std::isfinite(factor.drawdown30d) ||
                    !std::isfinite(factor.downsideVol30d) ||
                    !std::isfinite(factor.takerBuyRatio) ||
                    !std::isfinite(factor.fundingRate) ||
                    (!sentimentFactors.empty() &&
                     factor.observedAtMs <= sentimentFactors.back().observedAtMs)) return 11;
                sentimentFactors.push_back(factor);
            } catch (...) { return 11; }
        }
        market::SentimentIndex sentimentIndex;
        std::vector<market::MarketSentiment> sentimentSeries;
        for (std::size_t i = 0; i < sentimentFactors.size(); ++i) {
            const auto value = sentimentIndex.calculate(sentimentFactors, i);
            if (value.available) sentimentSeries.push_back(value);
        }
        if (sentimentSeries.empty()) {
            std::cerr << "[FAIL] insufficient valid historical sentiment observations\n";
            return 11;
        }

        const auto dataEnd = std::min(m15.candles.back().closeTimeMs,
                                      allFunding.back().timestampMs);
        const auto cutoff = requestedEndMs > 0 ? std::min(dataEnd, requestedEndMs) : dataEnd;
        if (cutoff <= startMs) {
            std::cerr << "[FAIL] requested range outside local data coverage\n";
            return 2;
        }
        const auto trim = [&](market::KlineSeries& series) {
            series.candles.erase(std::remove_if(series.candles.begin(), series.candles.end(),
                [&](const market::Candle& candle) {
                    return candle.closeTimeMs < startMs || candle.closeTimeMs > cutoff;
                }), series.candles.end());
        };
        trim(m1); trim(m15); trim(h1); trim(h4);
        if (m1.candles.empty() || m15.candles.size() < 2 ||
            h1.candles.size() < 216 || h4.candles.size() < 216 ||
            m1.candles.front().openTimeMs > m15.candles.front().openTimeMs ||
            m1.candles.back().closeTimeMs < m15.candles.back().closeTimeMs) {
            std::cerr << "[FAIL] insufficient local bars or 1m execution coverage\n";
            return 5;
        }
        for (std::size_t i = 1; i < m1.candles.size(); ++i) {
            if (m1.candles[i].openTimeMs - m1.candles[i - 1].openTimeMs != 60000) {
                std::cerr << "[FAIL] local 1m execution cache has a gap or duplicate\n";
                return 5;
            }
        }
        std::vector<FundingEvent> funding;
        for (const auto& event : allFunding)
            if (event.timestampMs >= startMs && event.timestampMs <= cutoff)
                funding.push_back(event);
        if (funding.empty()) {
            std::cerr << "[FAIL] no local funding events in requested range\n";
            return 4;
        }

        if (sharedTournamentOnly) {
            SharedRegimeGridTournamentConfig tournamentConfig;
            tournamentConfig.trainBars = 6U * 30U * 96U;
            tournamentConfig.testBars = 30U * 96U;
            tournamentConfig.maxFolds = 30;
            if (g35ForwardHoldout) {
                constexpr std::int64_t holdoutStartMs = 1794700800000LL; // 2026-11-15 00:00 UTC
                const auto holdout = std::lower_bound(
                    m15.candles.begin(), m15.candles.end(), holdoutStartMs,
                    [](const market::Candle& candle, std::int64_t time) {
                        return candle.openTimeMs < time;
                    });
                if (holdout == m15.candles.end() || holdout->openTimeMs != holdoutStartMs) {
                    std::cerr << "[FAIL] untouched G35 holdout start is not aligned to a closed 15m candle\n";
                    return 31;
                }
                tournamentConfig.oosStartIndexOverride = static_cast<std::size_t>(
                    std::distance(m15.candles.begin(), holdout));
                if (tournamentConfig.oosStartIndexOverride < tournamentConfig.trainBars ||
                    tournamentConfig.oosStartIndexOverride >= m15.candles.size()) {
                    std::cerr << "[FAIL] untouched G35 holdout does not follow the frozen training window\n";
                    return 31;
                }
                tournamentConfig.testBars = m15.candles.size() -
                    tournamentConfig.oosStartIndexOverride;
                tournamentConfig.maxFolds = 1;
            }
            tournamentConfig.base.execution.initialEquity = 10000.0;
            tournamentConfig.base.execution.maxRiskFraction = 0.01;
            tournamentConfig.base.execution.maxGrossLeverage = 1.0;
            tournamentConfig.base.execution.takerFeeRate = 0.0005;
            tournamentConfig.base.execution.slippageBps = 2.0;
            tournamentConfig.base.strategy.sentimentSeries = sentimentSeries;

            const auto tournament = SharedRegimeGridTournamentBacktest{}.run(
                m1, m15, h1, h4, funding, tournamentConfig);
            if (!tournament.valid) {
                std::cerr << "[FAIL] shared G0/G1/G2 tournament: "
                          << tournament.error << "\n";
                return 30;
            }

            const auto oosStartTime = tournament.oosStartTimeMs;
            const auto oosEndTime = tournament.oosEndTimeMs;
            market::KlineSeries minuteOos{m1.symbol, m1.interval, {}};
            const auto minuteBegin = std::lower_bound(
                m1.candles.begin(), m1.candles.end(), oosStartTime,
                [](const market::Candle& candle, std::int64_t time) {
                    return candle.openTimeMs < time;
                });
            const auto minuteEnd = std::upper_bound(
                minuteBegin, m1.candles.end(), oosEndTime,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.openTimeMs;
                });
            minuteOos.candles.assign(minuteBegin, minuteEnd);

            const auto writeGroup = [&](const SharedRegimeGridTournamentGroup& group) {
                const auto tradePath = path((group.name + "_trades.csv").c_str());
                std::ofstream tradesOut(tradePath);
                if (!tradesOut) return false;
                tradesOut << "group,position_id,source_order_id,sleeve,side,strategy_source,entry_time_ms,exit_time_ms,quantity,entry_price,exit_price,gross_pnl_usdt,fees_usdt,funding_usdt,net_pnl_usdt,entry_slippage_usdt,exit_slippage_usdt,total_slippage_usdt,initial_stop_price,initial_risk_usdt,mae_price,mfe_price,mae_r,mfe_r,stop_gap_loss_usdt,exit_reason\n";
                tradesOut << std::setprecision(12);
                for (const auto& trade : group.tradeLedger) {
                    if (trade.entryBar >= minuteOos.candles.size() ||
                        trade.exitBar >= minuteOos.candles.size()) return false;
                    tradesOut << group.name << ',' << trade.positionId << ','
                        << trade.sourceOrderId << ','
                        << (trade.sleeve == SharedPortfolioSleeve::Trend ? "trend" : "dynamic_grid") << ','
                        << (trade.side == SharedPortfolioSide::Long ? "long" : "short") << ','
                        << (((trade.sourceOrderId & 0xF000000000000000ULL) == 0x9000000000000000ULL)
                            ? "strategy001_long"
                            : (((trade.sourceOrderId & 0xF000000000000000ULL) == 0x8000000000000000ULL)
                                ? "sparrow_ema_only_long"
                                : (trade.sleeve == SharedPortfolioSleeve::DynamicGrid
                                    ? "dynamic_grid"
                                    : (trade.side == SharedPortfolioSide::Short
                                        ? "original_short" : "original_trend_long")))) << ','
                        << minuteOos.candles[trade.entryBar].openTimeMs << ','
                        << minuteOos.candles[trade.exitBar].openTimeMs << ','
                        << trade.quantity << ',' << trade.entryPrice << ','
                        << trade.exitPrice << ',' << trade.grossPnl << ','
                        << trade.fees << ',' << trade.funding << ','
                        << trade.netPnl << ',' << trade.entrySlippage << ','
                        << trade.exitSlippage << ',' << trade.totalSlippage << ','
                        << trade.initialStopPrice << ',' << trade.initialRiskUsdt << ','
                        << trade.maePrice << ',' << trade.mfePrice << ','
                        << trade.maeR << ',' << trade.mfeR << ','
                        << trade.stopGapLossUsdt << ',' << trade.exitReason << '\n';
                }
                tradesOut.flush();
                if (!tradesOut.good()) return false;

                const auto foldPath = path((group.name + "_folds.csv").c_str());
                std::ofstream foldsOut(foldPath);
                if (!foldsOut) return false;
                foldsOut << "fold,start_time_ms,end_time_ms,trades,wins,fees_usdt,slippage_usdt,funding_usdt,closed_trade_net_pnl_usdt\n";
                foldsOut << std::setprecision(12);
                for (std::size_t i = 0; i < group.foldLedger.size(); ++i) {
                    const auto& fold = group.foldLedger[i];
                    foldsOut << i + 1 << ',' << fold.startTimeMs << ','
                        << fold.endTimeMs << ',' << fold.trades << ','
                        << fold.wins << ',' << fold.fees << ','
                        << fold.slippage << ',' << fold.funding << ',' << fold.netPnl << '\n';
                }

                if (group.name.find("G39_") == 0) {
                    const auto schedulePath = path("G39_swing_grid_schedule.csv");
                    std::ofstream scheduleOut(schedulePath);
                    if (!scheduleOut) return false;
                    scheduleOut << "execution_bar_index,execution_time_ms,closed_h1_index,range_active,bounds_valid,support,resistance,atr,height,height_atr,plan_eligible,proposed_levels,accepted_levels,rejected_levels,level_index,side,entry,target,stop,quantity\n";
                    scheduleOut << std::setprecision(12);
                    for (const auto& revision : group.gridSchedule) {
                        const auto& b = revision.bounds;
                        if (revision.plan.levels.empty()) {
                            scheduleOut << revision.executionBarIndex << ',' << revision.executionTimeMs
                                << ',' << revision.closedH1Index << ',' << (revision.rangeActive ? 1 : 0)
                                << ',' << (b.valid ? 1 : 0) << ',' << b.support << ',' << b.resistance
                                << ',' << b.atr << ',' << b.height << ',' << b.heightAtr
                                << ',' << (revision.plan.eligible ? 1 : 0) << ','
                                << revision.plan.proposedLevels << ",0,"
                                << revision.plan.rejectedLevels << ",,,,,,\n";
                        } else {
                            for (std::size_t li = 0; li < revision.plan.levels.size(); ++li) {
                                const auto& level = revision.plan.levels[li];
                                scheduleOut << revision.executionBarIndex << ',' << revision.executionTimeMs
                                    << ',' << revision.closedH1Index << ',' << (revision.rangeActive ? 1 : 0)
                                    << ',' << (b.valid ? 1 : 0) << ',' << b.support << ',' << b.resistance
                                    << ',' << b.atr << ',' << b.height << ',' << b.heightAtr
                                    << ',' << (revision.plan.eligible ? 1 : 0) << ','
                                    << revision.plan.proposedLevels << ',' << revision.plan.levels.size()
                                    << ',' << revision.plan.rejectedLevels << ',' << li << ','
                                    << (level.isLong ? "long" : "short") << ',' << level.entry << ','
                                    << level.target << ',' << level.stop << ',' << level.quantity << '\n';
                            }
                        }
                    }
                    scheduleOut.flush();
                    if (!scheduleOut.good()) return false;
                }

                foldsOut.flush();
                return static_cast<bool>(foldsOut);
            };
            if (!writeGroup(tournament.g0) || !writeGroup(tournament.g1) ||
                !writeGroup(tournament.g2) || !writeGroup(tournament.matrixGridTuned) ||
                !writeGroup(tournament.sentimentGridTuned) ||
                !writeGroup(tournament.noLongEntries) ||
                !writeGroup(tournament.noShortEntries) ||
                !writeGroup(tournament.pullbackOnly) ||
                !writeGroup(tournament.breakoutOnly) ||
                !writeGroup(tournament.combinedOnly) ||
                !writeGroup(tournament.longPullbackShortBreakout) ||
                !writeGroup(tournament.longBreakoutShortPullback) ||
                !writeGroup(tournament.breakoutOnlyStopDelay4h) ||
                !writeGroup(tournament.breakoutOnlyStopDelay4hEmergency15R) ||
                !writeGroup(tournament.breakoutOnlyStopDelay4hEmergency20R) ||
                !writeGroup(tournament.breakoutRetestOnly) ||
                !writeGroup(tournament.breakoutRetestOnlyStopDelay4h) ||
                !writeGroup(tournament.longBreakoutRetestShortBreakout) ||
                !writeGroup(tournament.longBreakoutShortBreakoutRetest) ||
                !writeGroup(tournament.breakoutOnlyTrail1RLock05R) ||
                !writeGroup(tournament.breakoutOnlyTrail1RLock075R) ||
                !writeGroup(tournament.breakoutLongTrail1RLock05R) ||
                !writeGroup(tournament.breakoutShortTrail1RLock05R) ||
                !writeGroup(tournament.breakoutLongTrail2RLock1R) ||
                !writeGroup(tournament.breakoutShortTrail2RLock1R) ||
                !writeGroup(tournament.breakoutBothTrail2RLock1R) ||
                !writeGroup(tournament.breakoutBothTrail3RLock15R) ||
                !writeGroup(tournament.sparrowLongSwap) ||
                !writeGroup(tournament.strategy001LongSwap) ||
                !writeGroup(tournament.strategy001Roi2Stop10) ||
                !writeGroup(tournament.strategy001Roi1Stop5) ||
                !writeGroup(tournament.strategy001Roi2Stop5) ||
                !writeGroup(tournament.strategy001Roi3Stop10) ||
                !writeGroup(tournament.strategy001Reject4hRange) ||
                !writeGroup(tournament.breakoutShortOnly) ||
                !writeGroup(tournament.breakoutShortOnlyCostStress15x) ||
                !writeGroup(tournament.strategy001RejectRangeAndUpImpulse) ||
                !writeGroup(tournament.remainingRegimeLong) ||
                !writeGroup(tournament.g39SwingStructureGrid)) {
                std::cerr << "[FAIL] unable to write shared tournament ledgers\n";
                return 31;
            }

            const auto printGroup = [](const SharedRegimeGridTournamentGroup& group) {
                std::cout << group.name << "_final_equity_usdt: " << group.finalEquity << "\n"
                    << group.name << "_net_return_pct: " << group.netReturn * 100.0 << "\n"
                    << group.name << "_max_drawdown_pct: " << group.maxDrawdown * 100.0 << "\n"
                    << group.name << "_trades: " << group.trades << "\n"
                    << group.name << "_win_rate_pct: " << group.winRate * 100.0 << "\n"
                    << group.name << "_profit_factor: " << group.profitFactor << "\n"
                    << group.name << "_fees_usdt: " << group.fees << "\n"
                    << group.name << "_slippage_usdt: " << group.slippage << "\n"
                    << group.name << "_funding_usdt: " << group.funding << "\n"
                    << group.name << "_trend_trades: " << group.trendTrades << "\n"
                    << group.name << "_grid_trades: " << group.gridTrades << "\n"
                    << group.name << "_max_consecutive_losses: " << group.maxConsecutiveLosses << "\n"
                    << group.name << "_regime_transitions: " << group.regimeTransitions << "\n"
                    << group.name << "_eligible_grid_revisions: " << group.eligibleGridRevisions << "\n";
            };
            std::cout << std::setprecision(12)
                << "shared_tournament_folds: " << tournament.folds << "\n"
                << "shared_tournament_oos_start_ms: " << tournament.oosStartTimeMs << "\n"
                << "shared_tournament_oos_end_ms: " << tournament.oosEndTimeMs << "\n"
                << "shared_tournament_initial_equity_usdt: 10000\n"
                << "shared_tournament_grid_funding_drag_estimate: "
                << tournament.estimatedGridFundingCostRate << "\n"
                << "grid_selected_from_training: " << tournament.selectedGridCandidate << "\n"
                << "grid_training_gate_passed: "
                << (tournament.gridCandidatePassedTrainingGate ? "yes" : "no") << "\n"
                << "grid_training_trades: " << tournament.trainingGridTrades << "\n"
                << "grid_training_net_pnl_usdt: " << tournament.trainingGridNetPnl << "\n"
                << "grid_training_profit_factor: " << tournament.trainingGridProfitFactor << "\n"
                << "grid_training_max_drawdown: " << tournament.trainingGridMaxDrawdown << "\n"
                << "grid_candidate_count: " << tournament.trainingGridCandidateCount << "\n"
                << "grid_scored_independently: "
                << (tournament.trainingGridScoredIndependently ? "yes" : "no") << "\n"
                << "grid_selected_lookback_m15_bars: " << tournament.selectedGridLookbackBars << "\n"
                << "grid_selected_minimum_height_atr: " << tournament.selectedGridMinimumHeightAtr << "\n"
                << "grid_selected_stop_buffer_atr: " << tournament.selectedGridStopBufferAtr << "\n"
                << "grid_selected_intervals: " << tournament.selectedGridIntervals << "\n";
            printGroup(tournament.g0);
            printGroup(tournament.g1);
            printGroup(tournament.g2);
            printGroup(tournament.matrixGridTuned);
            printGroup(tournament.sentimentGridTuned);
            printGroup(tournament.noLongEntries);
            printGroup(tournament.noShortEntries);
            printGroup(tournament.pullbackOnly);
            printGroup(tournament.breakoutOnly);
            printGroup(tournament.combinedOnly);
            printGroup(tournament.longPullbackShortBreakout);
            printGroup(tournament.longBreakoutShortPullback);
            printGroup(tournament.breakoutOnlyStopDelay4h);
            printGroup(tournament.breakoutOnlyStopDelay4hEmergency15R);
            printGroup(tournament.breakoutOnlyStopDelay4hEmergency20R);
            printGroup(tournament.breakoutRetestOnly);
            printGroup(tournament.breakoutRetestOnlyStopDelay4h);
            printGroup(tournament.longBreakoutRetestShortBreakout);
            printGroup(tournament.longBreakoutShortBreakoutRetest);
            printGroup(tournament.breakoutOnlyTrail1RLock05R);
            printGroup(tournament.breakoutOnlyTrail1RLock075R);
            printGroup(tournament.breakoutLongTrail1RLock05R);
            printGroup(tournament.breakoutShortTrail1RLock05R);
            printGroup(tournament.breakoutLongTrail2RLock1R);
            printGroup(tournament.breakoutShortTrail2RLock1R);
            printGroup(tournament.breakoutBothTrail2RLock1R);
            printGroup(tournament.breakoutBothTrail3RLock15R);
            printGroup(tournament.sparrowLongSwap);
            printGroup(tournament.strategy001LongSwap);
            printGroup(tournament.strategy001Roi2Stop10);
            printGroup(tournament.strategy001Roi1Stop5);
            printGroup(tournament.strategy001Roi2Stop5);
            printGroup(tournament.strategy001Roi3Stop10);
            printGroup(tournament.strategy001Reject4hRange);
            printGroup(tournament.breakoutShortOnly);
            printGroup(tournament.breakoutShortOnlyCostStress15x);
            printGroup(tournament.strategy001RejectRangeAndUpImpulse);
            printGroup(tournament.remainingRegimeLong);
            printGroup(tournament.g39SwingStructureGrid);
            double sparrowLongNet = 0.0, originalShortNet = 0.0, gridNet = 0.0;
            std::size_t sparrowLongTrades = 0, originalShortTrades = 0, gridTrades = 0;
            for (const auto& trade : tournament.sparrowLongSwap.tradeLedger) {
                if ((trade.sourceOrderId & (std::uint64_t{1} << 63)) != 0) {
                    sparrowLongNet += trade.netPnl; ++sparrowLongTrades;
                } else if (trade.sleeve == SharedPortfolioSleeve::DynamicGrid) {
                    gridNet += trade.netPnl; ++gridTrades;
                } else {
                    originalShortNet += trade.netPnl; ++originalShortTrades;
                }
            }
            std::cout << "G28_sparrow_long_trades: " << sparrowLongTrades << "\n"
                      << "G28_sparrow_long_net_pnl_usdt: " << sparrowLongNet << "\n"
                      << "G28_original_short_trades: " << originalShortTrades << "\n"
                      << "G28_original_short_net_pnl_usdt: " << originalShortNet << "\n"
                      << "G28_unchanged_grid_trades: " << gridTrades << "\n"
                      << "G28_unchanged_grid_net_pnl_usdt: " << gridNet << "\n";
            double strategy001LongNet = 0.0, strategy001ShortNet = 0.0, strategy001GridNet = 0.0;
            std::size_t strategy001LongTrades = 0, strategy001ShortTrades = 0, strategy001GridTrades = 0;
            for (const auto& trade : tournament.strategy001LongSwap.tradeLedger) {
                if ((trade.sourceOrderId & 0xF000000000000000ULL) == 0x9000000000000000ULL) {
                    strategy001LongNet += trade.netPnl; ++strategy001LongTrades;
                } else if (trade.sleeve == SharedPortfolioSleeve::DynamicGrid) {
                    strategy001GridNet += trade.netPnl; ++strategy001GridTrades;
                } else {
                    strategy001ShortNet += trade.netPnl; ++strategy001ShortTrades;
                }
            }
            std::cout << "G29_strategy001_long_trades: " << strategy001LongTrades << "\n"
                      << "G29_strategy001_long_net_pnl_usdt: " << strategy001LongNet << "\n"
                      << "G29_original_short_trades: " << strategy001ShortTrades << "\n"
                      << "G29_original_short_net_pnl_usdt: " << strategy001ShortNet << "\n"
                      << "G29_unchanged_grid_trades: " << strategy001GridTrades << "\n"
                      << "G29_unchanged_grid_net_pnl_usdt: " << strategy001GridNet << "\n";
            std::cout << "trade_ledgers: " << directory
                      << "/G0_no_matrix_trades.csv, "
                      << directory << "/G1_matrix_trades.csv, "
                      << directory << "/G2_matrix_plus_sentiment_trades.csv, "
                      << directory << "/G4_matrix_grid_tuned_trades.csv, "
                      << directory << "/G5_matrix_sentiment_grid_tuned_trades.csv, "
                      << directory << "/G6_matrix_no_longs_trades.csv, "
                      << directory << "/G7_matrix_no_shorts_trades.csv, "
                      << directory << "/G8_matrix_pullback_only_trades.csv, "
                      << directory << "/G9_matrix_breakout_only_trades.csv, "
                      << directory << "/G10_matrix_combined_only_trades.csv, "
                      << directory << "/G11_long_pullback_short_breakout_trades.csv, "
                      << directory << "/G12_long_breakout_short_pullback_trades.csv, "
                      << directory << "/G13_breakout_only_stop_delay_4h_trades.csv, "
                      << directory << "/G14_breakout_only_stop_delay_4h_emergency_15R_trades.csv, "
                      << directory << "/G15_breakout_only_stop_delay_4h_emergency_20R_trades.csv, "
                      << directory << "/G16_breakout_retest_only_trades.csv, "
                      << directory << "/G17_breakout_retest_only_stop_delay_4h_trades.csv, "
                      << directory << "/G18_long_breakout_retest_short_breakout_trades.csv, "
                      << directory << "/G19_long_breakout_short_breakout_retest_trades.csv, "
                      << directory << "/G20_breakout_only_trail_1R_lock_05R_trades.csv, "
                      << directory << "/G21_breakout_only_trail_1R_lock_075R_trades.csv, "
                      << directory << "/G22_breakout_long_trail_1R_lock_05R_trades.csv, "
                      << directory << "/G23_breakout_short_trail_1R_lock_05R_trades.csv, "
                      << directory << "/G24_breakout_long_trail_2R_lock_1R_trades.csv, "
                      << directory << "/G25_breakout_short_trail_2R_lock_1R_trades.csv, "
                      << directory << "/G26_breakout_both_trail_2R_lock_1R_trades.csv, "
                      << directory << "/G27_breakout_both_trail_3R_lock_15R_trades.csv, "
                      << directory << "/G28_sparrow_long_original_short_original_grid_trades.csv, "
                      << directory << "/G29_strategy001_full_rules_original_short_original_grid_trades.csv, "
                      << directory << "/G30_strategy001_roi2_stop10_trades.csv, "
                      << directory << "/G31_strategy001_roi1_stop5_trades.csv, "
                      << directory << "/G32_strategy001_roi2_stop5_trades.csv, "
                      << directory << "/G33_strategy001_roi3_stop10_trades.csv, "
                      << directory << "/G34_strategy001_reject_4h_range_entries_trades.csv, "
                      << directory << "/G35_g9_breakout_short_only_original_grid_trades.csv, "
                      << directory << "/G36_strategy001_reject_4h_range_and_up_impulse_trades.csv, "
                      << directory << "/G37_g35_short_only_cost_stress_1p5x_trades.csv, "
                      << directory << "/G38_remaining_regime_long_original_short_original_grid_trades.csv\n";
            return 0;
        }

        // Three controlled groups use identical candles, funding, costs and portfolio constraints.
        RegimeStrategyBacktestConfig baselineConfig;
        baselineConfig.useDecisionMatrix = false;
        const auto baseline = RegimeStrategyBacktest{}.run(m15, h1, h4, funding, baselineConfig);
        if (!baseline.valid) {
            std::cerr << "[FAIL] baseline backtest rejected data: " << baseline.error << "\n";
            return 9;
        }

        RegimeStrategyBacktestConfig matrixOnlyConfig;
        matrixOnlyConfig.useDecisionMatrix = true;
        const auto matrixOnly = RegimeStrategyBacktest{}.run(m15, h1, h4, funding, matrixOnlyConfig);
        if (!matrixOnly.valid) {
            std::cerr << "[FAIL] matrix-only backtest rejected data: " << matrixOnly.error << "\n";
            return 7;
        }

        RegimeStrategyBacktestConfig matrixSentimentConfig;
        matrixSentimentConfig.useDecisionMatrix = true;
        matrixSentimentConfig.sentimentSeries = sentimentSeries;
        const auto matrixSentiment = RegimeStrategyBacktest{}.run(m15, h1, h4, funding, matrixSentimentConfig);
        if (!matrixSentiment.valid) {
            std::cerr << "[FAIL] matrix+sentiment backtest rejected data: " << matrixSentiment.error << "\n";
            return 12;
        }

        // Isolated research ablation: same matrix, sentiment, costs and risk;
        // only pullback entries additionally require a close beyond prior range.
        auto confirmedPullbackConfig = matrixSentimentConfig;
        confirmedPullbackConfig.requireBreakoutConfirmationForPullback = true;
        const auto confirmedPullback = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, confirmedPullbackConfig);
        if (!confirmedPullback.valid) {
            std::cerr << "[FAIL] confirmed-pullback ablation rejected data: "
                      << confirmedPullback.error << "\n";
            return 15;
        }

        // Isolated research ablation: keep the full matrix and sentiment,
        // but suppress only Downtrend breakout continuation entries.
        auto noDowntrendBreakoutConfig = confirmedPullbackConfig;
        noDowntrendBreakoutConfig.disableDowntrendBreakout = true;
        const auto noDowntrendBreakout = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, noDowntrendBreakoutConfig);
        if (!noDowntrendBreakout.valid) {
            std::cerr << "[FAIL] downtrend-breakout ablation rejected data: "
                      << noDowntrendBreakout.error << "\n";
            return 17;
        }

        // Isolated research ablation from group 5: additionally suppress
        // Uptrend pullback continuation entries, leaving every other route intact.
        auto noUptrendPullbackConfig = noDowntrendBreakoutConfig;
        noUptrendPullbackConfig.disableUptrendPullback = true;
        const auto noUptrendPullback = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, noUptrendPullbackConfig);
        if (!noUptrendPullback.valid) {
            std::cerr << "[FAIL] uptrend-pullback ablation rejected data: "
                      << noUptrendPullback.error << "\n";
            return 19;
        }

        // Isolated research ablation from group 6: suppress only Range entries.
        auto noRangeMeanReversionConfig = noUptrendPullbackConfig;
        noRangeMeanReversionConfig.disableRangeMeanReversion = true;
        const auto noRangeMeanReversion = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, noRangeMeanReversionConfig);
        if (!noRangeMeanReversion.valid) {
            std::cerr << "[FAIL] range mean-reversion ablation rejected data: "
                      << noRangeMeanReversion.error << "\n";
            return 21;
        }

        // Cost sensitivity on the group-7 signal/routing configuration.
        // Funding is unchanged; taker fees and slippage are stressed together.
        auto costStress15Config = noRangeMeanReversionConfig;
        costStress15Config.portfolio.takerFeeRate *= 1.5;
        costStress15Config.portfolio.slippageBps *= 1.5;
        const auto costStress15 = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, costStress15Config);
        if (!costStress15.valid) {
            std::cerr << "[FAIL] 1.5x cost stress rejected data: "
                      << costStress15.error << "\n";
            return 23;
        }
        auto costStress2Config = noRangeMeanReversionConfig;
        costStress2Config.portfolio.takerFeeRate *= 2.0;
        costStress2Config.portfolio.slippageBps *= 2.0;
        const auto costStress2 = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, costStress2Config);
        if (!costStress2.valid) {
            std::cerr << "[FAIL] 2x cost stress rejected data: "
                      << costStress2.error << "\n";
            return 24;
        }

        // Group 10 starts from group 7 and suppresses only Downtrend pullbacks
        // whose signal-time sentiment observation is unavailable.
        auto sentimentAvailableDowntrendPullbackConfig = noRangeMeanReversionConfig;
        sentimentAvailableDowntrendPullbackConfig.requireAvailableSentimentForDowntrendPullback = true;
        const auto sentimentAvailableDowntrendPullback = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, sentimentAvailableDowntrendPullbackConfig);
        if (!sentimentAvailableDowntrendPullback.valid) {
            std::cerr << "[FAIL] sentiment-availability ablation rejected data: "
                      << sentimentAvailableDowntrendPullback.error << "\n";
            return 27;
        }

        // Group 11 starts from group 7 and suppresses only Downtrend pullbacks
        // when the valid sentiment assessment is Greed or ExtremeGreed.
        auto greedDowntrendPullbackConfig = noRangeMeanReversionConfig;
        greedDowntrendPullbackConfig.disableDowntrendPullbackInGreed = true;
        const auto greedDowntrendPullback = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, greedDowntrendPullbackConfig);
        if (!greedDowntrendPullback.valid) {
            std::cerr << "[FAIL] greed sentiment ablation rejected data: "
                      << greedDowntrendPullback.error << "\n";
            return 29;
        }

        // Group 12/13 stress the exact Group-11 strategy under higher taker fees
        // and slippage. Signals, risk limits and funding remain unchanged.
        auto greedCostStress15Config = greedDowntrendPullbackConfig;
        greedCostStress15Config.portfolio.takerFeeRate *= 1.5;
        greedCostStress15Config.portfolio.slippageBps *= 1.5;
        const auto greedCostStress15 = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, greedCostStress15Config);
        if (!greedCostStress15.valid) {
            std::cerr << "[FAIL] Group-11 1.5x cost stress failed: "
                      << greedCostStress15.error << "\n";
            return 31;
        }
        auto greedCostStress2Config = greedDowntrendPullbackConfig;
        greedCostStress2Config.portfolio.takerFeeRate *= 2.0;
        greedCostStress2Config.portfolio.slippageBps *= 2.0;
        const auto greedCostStress2 = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, greedCostStress2Config);
        if (!greedCostStress2.valid) {
            std::cerr << "[FAIL] Group-11 2x cost stress failed: "
                      << greedCostStress2.error << "\n";
            return 32;
        }


        // Decompose the 1.5x combined cost stress into fee-only and
        // slippage-only changes, preserving all Group-11 signals and funding.
        auto greedFeeOnly15Config = greedDowntrendPullbackConfig;
        greedFeeOnly15Config.portfolio.takerFeeRate *= 1.5;
        const auto greedFeeOnly15 = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, greedFeeOnly15Config);
        if (!greedFeeOnly15.valid) {
            std::cerr << "[FAIL] Group-11 fee-only stress failed: "
                      << greedFeeOnly15.error << "\n";
            return 35;
        }
        auto greedSlippageOnly15Config = greedDowntrendPullbackConfig;
        greedSlippageOnly15Config.portfolio.slippageBps *= 1.5;
        const auto greedSlippageOnly15 = RegimeStrategyBacktest{}.run(
            m15, h1, h4, funding, greedSlippageOnly15Config);
        if (!greedSlippageOnly15.valid) {
            std::cerr << "[FAIL] Group-11 slippage-only stress failed: "
                      << greedSlippageOnly15.error << "\n";
            return 36;
        }

        RegimeWalkForwardConfig baselineWalkConfig;
        baselineWalkConfig.base.useDecisionMatrix = false;
        const auto baselineWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, baselineWalkConfig);
        if (!baselineWalkForward.valid) {
            std::cerr << "[FAIL] baseline walk-forward OOS failed: " << baselineWalkForward.error << "\n";
            return 10;
        }

        RegimeWalkForwardConfig matrixOnlyWalkConfig;
        matrixOnlyWalkConfig.base.useDecisionMatrix = true;
        const auto matrixOnlyWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, matrixOnlyWalkConfig);
        if (!matrixOnlyWalkForward.valid) {
            std::cerr << "[FAIL] matrix-only walk-forward OOS failed: " << matrixOnlyWalkForward.error << "\n";
            return 8;
        }

        RegimeWalkForwardConfig matrixSentimentWalkConfig;
        matrixSentimentWalkConfig.base.useDecisionMatrix = true;
        matrixSentimentWalkConfig.base.sentimentSeries = sentimentSeries;
        const auto matrixSentimentWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, matrixSentimentWalkConfig);
        if (!matrixSentimentWalkForward.valid) {
            std::cerr << "[FAIL] matrix+sentiment walk-forward OOS failed: " << matrixSentimentWalkForward.error << "\n";
            return 13;
        }

        RegimeWalkForwardConfig confirmedPullbackWalkConfig;
        confirmedPullbackWalkConfig.base = confirmedPullbackConfig;
        const auto confirmedPullbackWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, confirmedPullbackWalkConfig);
        if (!confirmedPullbackWalkForward.valid) {
            std::cerr << "[FAIL] confirmed-pullback walk-forward OOS failed: "
                      << confirmedPullbackWalkForward.error << "\n";
            return 16;
        }

        RegimeWalkForwardConfig noDowntrendBreakoutWalkConfig;
        noDowntrendBreakoutWalkConfig.base = noDowntrendBreakoutConfig;
        const auto noDowntrendBreakoutWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, noDowntrendBreakoutWalkConfig);
        if (!noDowntrendBreakoutWalkForward.valid) {
            std::cerr << "[FAIL] downtrend-breakout walk-forward OOS failed: "
                      << noDowntrendBreakoutWalkForward.error << "\n";
            return 18;
        }

        RegimeWalkForwardConfig noUptrendPullbackWalkConfig;
        noUptrendPullbackWalkConfig.base = noUptrendPullbackConfig;
        const auto noUptrendPullbackWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, noUptrendPullbackWalkConfig);
        if (!noUptrendPullbackWalkForward.valid) {
            std::cerr << "[FAIL] uptrend-pullback walk-forward OOS failed: "
                      << noUptrendPullbackWalkForward.error << "\n";
            return 20;
        }

        RegimeWalkForwardConfig noRangeMeanReversionWalkConfig;
        noRangeMeanReversionWalkConfig.base = noRangeMeanReversionConfig;
        const auto noRangeMeanReversionWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, noRangeMeanReversionWalkConfig);
        if (!noRangeMeanReversionWalkForward.valid) {
            std::cerr << "[FAIL] range mean-reversion walk-forward OOS failed: "
                      << noRangeMeanReversionWalkForward.error << "\n";
            return 22;
        }

        RegimeWalkForwardConfig costStress15WalkConfig;
        costStress15WalkConfig.base = costStress15Config;
        const auto costStress15WalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, costStress15WalkConfig);
        if (!costStress15WalkForward.valid) {
            std::cerr << "[FAIL] 1.5x cost stress walk-forward OOS failed: "
                      << costStress15WalkForward.error << "\n";
            return 25;
        }
        RegimeWalkForwardConfig costStress2WalkConfig;
        costStress2WalkConfig.base = costStress2Config;
        const auto costStress2WalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, costStress2WalkConfig);
        if (!costStress2WalkForward.valid) {
            std::cerr << "[FAIL] 2x cost stress walk-forward OOS failed: "
                      << costStress2WalkForward.error << "\n";
            return 26;
        }

        RegimeWalkForwardConfig sentimentAvailableDowntrendPullbackWalkConfig;
        sentimentAvailableDowntrendPullbackWalkConfig.base = sentimentAvailableDowntrendPullbackConfig;
        const auto sentimentAvailableDowntrendPullbackWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, sentimentAvailableDowntrendPullbackWalkConfig);
        if (!sentimentAvailableDowntrendPullbackWalkForward.valid) {
            std::cerr << "[FAIL] sentiment-availability walk-forward OOS failed: "
                      << sentimentAvailableDowntrendPullbackWalkForward.error << "\n";
            return 28;
        }

        RegimeWalkForwardConfig greedDowntrendPullbackWalkConfig;
        greedDowntrendPullbackWalkConfig.base = greedDowntrendPullbackConfig;
        const auto greedDowntrendPullbackWalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, greedDowntrendPullbackWalkConfig);
        if (!greedDowntrendPullbackWalkForward.valid) {
            std::cerr << "[FAIL] greed sentiment walk-forward OOS failed: "
                      << greedDowntrendPullbackWalkForward.error << "\n";
            return 30;
        }


        // Independent dynamic-grid OOS ablation. It reuses each trend WFO's
        // frozen OOS regime path but does not combine grid and trend positions.
        DynamicRangeGridWalkForwardConfig dynamicGridConfig;
        dynamicGridConfig.simulation.initialEquity = 10000.0;
        dynamicGridConfig.simulation.maxLeverage = 1.0;
        dynamicGridConfig.simulation.maxAggregateRiskFraction = 0.01;
        dynamicGridConfig.plan.minimumNetRewardRisk = 2.5;
        const auto group7DynamicGrid = DynamicRangeGridWalkForwardBacktest{}.run(
            m1, m15, h1, funding, noRangeMeanReversionWalkForward, dynamicGridConfig);
        if (!group7DynamicGrid.valid) {
            std::cerr << "[FAIL] Group-7 dynamic-grid OOS failed: "
                      << group7DynamicGrid.error << "\n";
            return 58;
        }
        const auto group11DynamicGrid = DynamicRangeGridWalkForwardBacktest{}.run(
            m1, m15, h1, funding, greedDowntrendPullbackWalkForward, dynamicGridConfig);
        if (!group11DynamicGrid.valid) {
            std::cerr << "[FAIL] Group-11 dynamic-grid OOS failed: "
                      << group11DynamicGrid.error << "\n";
            return 59;
        }

        const auto lockedCandidates = [](const RegimeWalkForwardResult& baseline) {
            std::vector<std::size_t> selected;
            selected.reserve(baseline.ledger.size());
            for (const auto& fold : baseline.ledger)
                selected.push_back(fold.selectedCandidate);
            return selected;
        };
        const auto group7LockedCandidates = lockedCandidates(noRangeMeanReversionWalkForward);
        const auto group11LockedCandidates = lockedCandidates(greedDowntrendPullbackWalkForward);

        // Exit-delay ablation: compare baseline with fixed 1h/2h delays.
        // Run both Group-7 and Group-11 under identical rolling OOS windows.
        RegimeWalkForwardConfig group7Delay1hConfig;
        group7Delay1hConfig.base = noRangeMeanReversionConfig;
        group7Delay1hConfig.fixedCandidateByFold = group7LockedCandidates;
        group7Delay1hConfig.base.portfolio.transitionExitDelayBars = 4;
        const auto group7Delay1h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group7Delay1hConfig);
        if (!group7Delay1h.valid) {
            std::cerr << "[FAIL] Group-7 1h transition-delay WFO failed: "
                      << group7Delay1h.error << "\n";
            return 40;
        }
        RegimeWalkForwardConfig group7Delay2hConfig;
        group7Delay2hConfig.base = noRangeMeanReversionConfig;
        group7Delay2hConfig.fixedCandidateByFold = group7LockedCandidates;
        group7Delay2hConfig.base.portfolio.transitionExitDelayBars = 8;
        const auto group7Delay2h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group7Delay2hConfig);
        if (!group7Delay2h.valid) {
            std::cerr << "[FAIL] Group-7 2h transition-delay WFO failed: "
                      << group7Delay2h.error << "\n";
            return 41;
        }
        RegimeWalkForwardConfig group11Delay1hConfig;
        group11Delay1hConfig.base = greedDowntrendPullbackConfig;
        group11Delay1hConfig.fixedCandidateByFold = group11LockedCandidates;
        group11Delay1hConfig.base.portfolio.transitionExitDelayBars = 4;
        const auto group11Delay1h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group11Delay1hConfig);
        if (!group11Delay1h.valid) {
            std::cerr << "[FAIL] Group-11 1h transition-delay WFO failed: "
                      << group11Delay1h.error << "\n";
            return 42;
        }
        RegimeWalkForwardConfig group11Delay2hConfig;
        group11Delay2hConfig.base = greedDowntrendPullbackConfig;
        group11Delay2hConfig.fixedCandidateByFold = group11LockedCandidates;
        group11Delay2hConfig.base.portfolio.transitionExitDelayBars = 8;
        const auto group11Delay2h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group11Delay2hConfig);
        if (!group11Delay2h.valid) {
            std::cerr << "[FAIL] Group-11 2h transition-delay WFO failed: "
                      << group11Delay2h.error << "\n";
            return 43;
        }

        // Narrow ablation: only Downtrend -> Range exits are delayed.
        RegimeWalkForwardConfig group7DownToRange1hConfig;
        group7DownToRange1hConfig.base = noRangeMeanReversionConfig;
        group7DownToRange1hConfig.base.portfolio.downtrendToRangeExitDelayBars = 4;
        group7DownToRange1hConfig.fixedCandidateByFold = group7LockedCandidates;
        const auto group7DownToRange1h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group7DownToRange1hConfig);
        if (!group7DownToRange1h.valid) {
            std::cerr << "[FAIL] Group-7 downtrend-to-range 1h WFO failed: "
                      << group7DownToRange1h.error << "\n";
            return 46;
        }
        RegimeWalkForwardConfig group7DownToRange2hConfig;
        group7DownToRange2hConfig.base = noRangeMeanReversionConfig;
        group7DownToRange2hConfig.base.portfolio.downtrendToRangeExitDelayBars = 8;
        group7DownToRange2hConfig.fixedCandidateByFold = group7LockedCandidates;
        const auto group7DownToRange2h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group7DownToRange2hConfig);
        if (!group7DownToRange2h.valid) {
            std::cerr << "[FAIL] Group-7 downtrend-to-range 2h WFO failed: "
                      << group7DownToRange2h.error << "\n";
            return 47;
        }
        RegimeWalkForwardConfig group11DownToRange1hConfig;
        group11DownToRange1hConfig.base = greedDowntrendPullbackConfig;
        group11DownToRange1hConfig.base.portfolio.downtrendToRangeExitDelayBars = 4;
        group11DownToRange1hConfig.fixedCandidateByFold = group11LockedCandidates;
        const auto group11DownToRange1h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group11DownToRange1hConfig);
        if (!group11DownToRange1h.valid) {
            std::cerr << "[FAIL] Group-11 downtrend-to-range 1h WFO failed: "
                      << group11DownToRange1h.error << "\n";
            return 48;
        }
        RegimeWalkForwardConfig group11DownToRange2hConfig;
        group11DownToRange2hConfig.base = greedDowntrendPullbackConfig;
        group11DownToRange2hConfig.base.portfolio.downtrendToRangeExitDelayBars = 8;
        group11DownToRange2hConfig.fixedCandidateByFold = group11LockedCandidates;
        const auto group11DownToRange2h = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group11DownToRange2hConfig);
        if (!group11DownToRange2h.valid) {
            std::cerr << "[FAIL] Group-11 downtrend-to-range 2h WFO failed: "
                      << group11DownToRange2h.error << "\n";
            return 49;
        }

        // Conditional experiment (offline WFO trigger: [run-matrix-backtest]):
        // only defer the Downtrend -> Range exit when
        // the same closed-H1 snapshot still has directional efficiency >= 0.25.
        // 0.25 is the classifier's existing rangeEfficiencyMax boundary; it is
        // fixed ex ante and does not use OOS trade outcomes for tuning.
        RegimeWalkForwardConfig group7DownToRangeEfficiencyGateConfig;
        group7DownToRangeEfficiencyGateConfig.base = noRangeMeanReversionConfig;
        group7DownToRangeEfficiencyGateConfig.base.portfolio.downtrendToRangeExitDelayBars = 4;
        group7DownToRangeEfficiencyGateConfig.base.portfolio.downtrendToRangeDelayMinEfficiency = 0.25;
        group7DownToRangeEfficiencyGateConfig.fixedCandidateByFold = group7LockedCandidates;
        const auto group7DownToRangeEfficiencyGate = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group7DownToRangeEfficiencyGateConfig);
        if (!group7DownToRangeEfficiencyGate.valid) {
            std::cerr << "[FAIL] Group-7 conditional downtrend-to-range WFO failed: "
                      << group7DownToRangeEfficiencyGate.error << "\n";
            return 51;
        }
        RegimeWalkForwardConfig group11DownToRangeEfficiencyGateConfig;
        group11DownToRangeEfficiencyGateConfig.base = greedDowntrendPullbackConfig;
        group11DownToRangeEfficiencyGateConfig.base.portfolio.downtrendToRangeExitDelayBars = 4;
        group11DownToRangeEfficiencyGateConfig.base.portfolio.downtrendToRangeDelayMinEfficiency = 0.25;
        group11DownToRangeEfficiencyGateConfig.fixedCandidateByFold = group11LockedCandidates;
        const auto group11DownToRangeEfficiencyGate = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group11DownToRangeEfficiencyGateConfig);
        if (!group11DownToRangeEfficiencyGate.valid) {
            std::cerr << "[FAIL] Group-11 conditional downtrend-to-range WFO failed: "
                      << group11DownToRangeEfficiencyGate.error << "\n";
            return 52;
        }

        // Controlled routing ablation: re-enable only Range mean-reversion
        // while locking each fold to the candidate selected by the no-range baseline.
        // This isolates the incremental effect of allowing the range strategy to trade.
        auto group7RangeEnabledBase = noRangeMeanReversionConfig;
        group7RangeEnabledBase.disableRangeMeanReversion = false;
        RegimeWalkForwardConfig group7RangeEnabledConfig;
        group7RangeEnabledConfig.base = group7RangeEnabledBase;
        group7RangeEnabledConfig.fixedCandidateByFold = group7LockedCandidates;
        const auto group7RangeEnabled = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group7RangeEnabledConfig);
        if (!group7RangeEnabled.valid) {
            std::cerr << "[FAIL] Group-7 range-enabled WFO failed: "
                      << group7RangeEnabled.error << "\n";
            return 53;
        }

        auto group11RangeEnabledBase = greedDowntrendPullbackConfig;
        group11RangeEnabledBase.disableRangeMeanReversion = false;
        RegimeWalkForwardConfig group11RangeEnabledConfig;
        group11RangeEnabledConfig.base = group11RangeEnabledBase;
        group11RangeEnabledConfig.fixedCandidateByFold = group11LockedCandidates;
        const auto group11RangeEnabled = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group11RangeEnabledConfig);
        if (!group11RangeEnabled.valid) {
            std::cerr << "[FAIL] Group-11 range-enabled WFO failed: "
                      << group11RangeEnabled.error << "\n";
            return 54;
        }

        // Single-variable ablation: require the closed signal candle body to
        // agree with the mean-reversion direction; all other settings and
        // fold-selected trend candidates remain locked to the prior groups.
        auto group16RangeCandleConfirmedBase = group7RangeEnabledBase;
        group16RangeCandleConfirmedBase.range.requireDirectionalCandleConfirmation = true;
        RegimeWalkForwardConfig group16RangeCandleConfirmedConfig;
        group16RangeCandleConfirmedConfig.base = group16RangeCandleConfirmedBase;
        group16RangeCandleConfirmedConfig.fixedCandidateByFold = group7LockedCandidates;
        const auto group16RangeCandleConfirmed = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group16RangeCandleConfirmedConfig);
        if (!group16RangeCandleConfirmed.valid) {
            std::cerr << "[FAIL] Group-16 range candle-confirmed WFO failed: "
                      << group16RangeCandleConfirmed.error << "\n";
            return 55;
        }

        auto group17RangeCandleConfirmedBase = group11RangeEnabledBase;
        group17RangeCandleConfirmedBase.range.requireDirectionalCandleConfirmation = true;
        RegimeWalkForwardConfig group17RangeCandleConfirmedConfig;
        group17RangeCandleConfirmedConfig.base = group17RangeCandleConfirmedBase;
        group17RangeCandleConfirmedConfig.fixedCandidateByFold = group11LockedCandidates;
        const auto group17RangeCandleConfirmed = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, group17RangeCandleConfirmedConfig);
        if (!group17RangeCandleConfirmed.valid) {
            std::cerr << "[FAIL] Group-17 range candle-confirmed WFO failed: "
                      << group17RangeCandleConfirmed.error << "\n";
            return 56;
        }

        RegimeWalkForwardConfig greedCostStress15WalkConfig;
        greedCostStress15WalkConfig.base = greedCostStress15Config;
        const auto greedCostStress15WalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, greedCostStress15WalkConfig);
        if (!greedCostStress15WalkForward.valid) {
            std::cerr << "[FAIL] Group-11 1.5x cost stress WFO failed: "
                      << greedCostStress15WalkForward.error << "\n";
            return 33;
        }
        RegimeWalkForwardConfig greedCostStress2WalkConfig;
        greedCostStress2WalkConfig.base = greedCostStress2Config;
        const auto greedCostStress2WalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, greedCostStress2WalkConfig);
        if (!greedCostStress2WalkForward.valid) {
            std::cerr << "[FAIL] Group-11 2x cost stress WFO failed: "
                      << greedCostStress2WalkForward.error << "\n";
            return 34;
        }


        RegimeWalkForwardConfig greedFeeOnly15WalkConfig;
        greedFeeOnly15WalkConfig.base = greedFeeOnly15Config;
        const auto greedFeeOnly15WalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, greedFeeOnly15WalkConfig);
        if (!greedFeeOnly15WalkForward.valid) {
            std::cerr << "[FAIL] Group-11 fee-only stress WFO failed: "
                      << greedFeeOnly15WalkForward.error << "\n";
            return 37;
        }
        RegimeWalkForwardConfig greedSlippageOnly15WalkConfig;
        greedSlippageOnly15WalkConfig.base = greedSlippageOnly15Config;
        const auto greedSlippageOnly15WalkForward = RegimeWalkForwardBacktest{}.run(
            m15, h1, h4, funding, greedSlippageOnly15WalkConfig);
        if (!greedSlippageOnly15WalkForward.valid) {
            std::cerr << "[FAIL] Group-11 slippage-only stress WFO failed: "
                      << greedSlippageOnly15WalkForward.error << "\n";
            return 38;
        }

        if (!writeLedger((std::filesystem::path("reports") / "group1_baseline_trades.csv").string(), "baseline", baseline.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group2_matrix_only_trades.csv").string(), "matrix_only", matrixOnly.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group3_matrix_sentiment_trades.csv").string(), "matrix_sentiment", matrixSentiment.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group4_confirmed_pullback_trades.csv").string(), "confirmed_pullback", confirmedPullback.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group5_no_downtrend_breakout_trades.csv").string(), "no_downtrend_breakout", noDowntrendBreakout.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group6_no_uptrend_pullback_trades.csv").string(), "no_uptrend_pullback", noUptrendPullback.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group7_no_range_mean_reversion_trades.csv").string(), "no_range_mean_reversion", noRangeMeanReversion.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group8_cost_stress_1p5_trades.csv").string(), "cost_stress_1p5", costStress15.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group9_cost_stress_2x_trades.csv").string(), "cost_stress_2x", costStress2.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group10_sentiment_available_downtrend_pullback_trades.csv").string(), "sentiment_available_downtrend_pullback", sentimentAvailableDowntrendPullback.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group11_greed_downtrend_pullback_trades.csv").string(), "greed_downtrend_pullback", greedDowntrendPullback.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group12_greed_filter_cost_1p5_trades.csv").string(), "greed_filter_cost_1p5", greedCostStress15.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group13_greed_filter_cost_2x_trades.csv").string(), "greed_filter_cost_2x", greedCostStress2.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group14_greed_filter_fee_only_1p5_trades.csv").string(), "greed_filter_fee_only_1p5", greedFeeOnly15.portfolio, m15) ||
            !writeLedger((std::filesystem::path("reports") / "group15_greed_filter_slippage_only_1p5_trades.csv").string(), "greed_filter_slippage_only_1p5", greedSlippageOnly15.portfolio, m15)) {
            std::cerr << "[FAIL] unable to write trade ledgers\n";
            return 14;
        }
        if (!writeCalendarBreakdown(
                (std::filesystem::path("reports") / "group11_calendar_breakdown.csv").string(),
                greedDowntrendPullback.portfolio, m15)) {
            std::cerr << "[FAIL] unable to write Group-11 calendar breakdown\\n";
            return 15;
        }

        if (!writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_walk_forward_folds.csv").string(),
                "group7", noRangeMeanReversionWalkForward, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_walk_forward_folds.csv").string(),
                "group11", greedDowntrendPullbackWalkForward, m15)) {
            std::cerr << "[FAIL] unable to write walk-forward fold ledgers\\n";
            return 16;
        }
        
        if (!writeDynamicGridWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_dynamic_grid_walk_forward.csv").string(),
                "group7_dynamic_grid_only", group7DynamicGrid, m1, m15) ||
            !writeDynamicGridWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_dynamic_grid_walk_forward.csv").string(),
                "group11_dynamic_grid_only", group11DynamicGrid, m1, m15)) {
            std::cerr << "[FAIL] unable to write dynamic-grid OOS ledgers\\n";
            return 60;
        }

        if (!writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_delay1h_walk_forward_folds.csv").string(),
                "group7_delay1h", group7Delay1h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_delay2h_walk_forward_folds.csv").string(),
                "group7_delay2h", group7Delay2h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_delay1h_walk_forward_folds.csv").string(),
                "group11_delay1h", group11Delay1h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_delay2h_walk_forward_folds.csv").string(),
                "group11_delay2h", group11Delay2h, m15)) {
            std::cerr << "[FAIL] unable to write transition-delay OOS fold ledgers\\n";
            return 44;
        }

        if (!writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_down_to_range_1h_walk_forward_folds.csv").string(),
                "group7_down_to_range_1h", group7DownToRange1h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_down_to_range_2h_walk_forward_folds.csv").string(),
                "group7_down_to_range_2h", group7DownToRange2h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_down_to_range_1h_walk_forward_folds.csv").string(),
                "group11_down_to_range_1h", group11DownToRange1h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_down_to_range_2h_walk_forward_folds.csv").string(),
                "group11_down_to_range_2h", group11DownToRange2h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_down_to_range_1h_walk_forward_trades.csv").string(),
                "group7_down_to_range_1h", group7DownToRange1h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_down_to_range_2h_walk_forward_trades.csv").string(),
                "group7_down_to_range_2h", group7DownToRange2h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_down_to_range_1h_walk_forward_trades.csv").string(),
                "group11_down_to_range_1h", group11DownToRange1h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_down_to_range_2h_walk_forward_trades.csv").string(),
                "group11_down_to_range_2h", group11DownToRange2h, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_down_to_range_efficiency_gate_folds.csv").string(),
                "group7_down_to_range_efficiency_gate", group7DownToRangeEfficiencyGate, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_down_to_range_efficiency_gate_folds.csv").string(),
                "group11_down_to_range_efficiency_gate", group11DownToRangeEfficiencyGate, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_down_to_range_efficiency_gate_trades.csv").string(),
                "group7_down_to_range_efficiency_gate", group7DownToRangeEfficiencyGate, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_down_to_range_efficiency_gate_trades.csv").string(),
                "group11_down_to_range_efficiency_gate", group11DownToRangeEfficiencyGate, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group7_range_enabled_walk_forward_folds.csv").string(),
                "group7_range_enabled", group7RangeEnabled, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group11_range_enabled_walk_forward_folds.csv").string(),
                "group11_range_enabled", group11RangeEnabled, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_range_enabled_walk_forward_trades.csv").string(),
                "group7_range_enabled", group7RangeEnabled, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_range_enabled_walk_forward_trades.csv").string(),
                "group11_range_enabled", group11RangeEnabled, m15)) {
            std::cerr << "[FAIL] unable to write targeted downtrend-to-range ledgers\\n";
            return 50;
        }

        if (!writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group16_range_candle_confirmed_folds.csv").string(),
                "group16_range_candle_confirmed", group16RangeCandleConfirmed, m15) ||
            !writeWalkForwardLedger(
                (std::filesystem::path("reports") / "group17_range_candle_confirmed_folds.csv").string(),
                "group17_range_candle_confirmed", group17RangeCandleConfirmed, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group16_range_candle_confirmed_trades.csv").string(),
                "group16_range_candle_confirmed", group16RangeCandleConfirmed, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group17_range_candle_confirmed_trades.csv").string(),
                "group17_range_candle_confirmed", group17RangeCandleConfirmed, m15)) {
            std::cerr << "[FAIL] unable to write range candle-confirmation ledgers\n";
            return 57;
        }

        if (!writeWalkForwardTransitionLedger(
                (std::filesystem::path("reports") / "group7_walk_forward_transitions.csv").string(),
                "group7", noRangeMeanReversionWalkForward) ||
            !writeWalkForwardTransitionLedger(
                (std::filesystem::path("reports") / "group11_walk_forward_transitions.csv").string(),
                "group11", greedDowntrendPullbackWalkForward)) {
            std::cerr << "[FAIL] unable to write OOS transition ledgers\\n";
            return 18;
        }

        if (!writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_walk_forward_trades.csv").string(),
                "group7", noRangeMeanReversionWalkForward, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_walk_forward_trades.csv").string(),
                "group11", greedDowntrendPullbackWalkForward, m15)) {
            std::cerr << "[FAIL] unable to write OOS trade ledgers\\n";
            return 17;
        }
        if (!writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_delay1h_walk_forward_trades.csv").string(),
                "group7_delay1h", group7Delay1h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group7_delay2h_walk_forward_trades.csv").string(),
                "group7_delay2h", group7Delay2h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_delay1h_walk_forward_trades.csv").string(),
                "group11_delay1h", group11Delay1h, m15) ||
            !writeWalkForwardTradeLedger(
                (std::filesystem::path("reports") / "group11_delay2h_walk_forward_trades.csv").string(),
                "group11_delay2h", group11Delay2h, m15)) {
            std::cerr << "[FAIL] unable to write delayed-exit OOS trade ledgers\\n";
            return 45;
        }

        if (!writeWalkForwardExitFollowthroughLedger(
                (std::filesystem::path("reports") / "group7_walk_forward_exit_followthrough.csv").string(),
                "group7", noRangeMeanReversionWalkForward, m15) ||
            !writeWalkForwardExitFollowthroughLedger(
                (std::filesystem::path("reports") / "group11_walk_forward_exit_followthrough.csv").string(),
                "group11", greedDowntrendPullbackWalkForward, m15)) {
            std::cerr << "[FAIL] unable to write OOS exit follow-through ledgers\n";
            return 19;
        }

        const auto printDelaySummary = [](const char* name,
                                           const RegimeWalkForwardResult& result) {
            std::cout << name
                      << "_folds: " << result.folds
                      << " trades: " << result.trades
                      << " return_pct: " << result.totalReturn * 100.0
                      << " max_fold_dd_pct: " << result.maxFoldDrawdown * 100.0
                      << " fees_usdt: " << result.fees
                      << " funding_usdt: " << result.funding << "\n";
        };
        printDelaySummary("group7_delay1h", group7Delay1h);
        printDelaySummary("group7_delay2h", group7Delay2h);
        printDelaySummary("group11_delay1h", group11Delay1h);
        printDelaySummary("group11_delay2h", group11Delay2h);
        printDelaySummary("group7_down_to_range_1h", group7DownToRange1h);
        printDelaySummary("group7_down_to_range_2h", group7DownToRange2h);
        printDelaySummary("group11_down_to_range_1h", group11DownToRange1h);
        printDelaySummary("group11_down_to_range_2h", group11DownToRange2h);
        printDelaySummary("group7_down_to_range_efficiency_gate", group7DownToRangeEfficiencyGate);
        printDelaySummary("group11_down_to_range_efficiency_gate", group11DownToRangeEfficiencyGate);
        const auto printGridSummary = [](const char* name,
                                         const DynamicRangeGridWalkForwardResult& result) {
            std::cout << name << "_grid_only_folds: " << result.folds
                      << " fills: " << result.fills
                      << " return_pct: " << result.totalReturn * 100.0
                      << " fees_usdt: " << result.fees
                      << " funding_usdt: " << result.funding
                      << " stop_exits: " << result.stopExits
                      << " target_exits: " << result.targetExits
                      << " regime_unwinds: " << result.regimeUnwinds << "\n";
        };
        printGridSummary("group7", group7DynamicGrid);
        printGridSummary("group11", group11DynamicGrid);

        std::cout << "trade_ledger_group1_rows: " << baseline.portfolio.ledger.size() << "\n"
                  << "trade_ledger_group2_rows: " << matrixOnly.portfolio.ledger.size() << "\n"
                  << "trade_ledger_group3_rows: " << matrixSentiment.portfolio.ledger.size() << "\n"
                  << "trade_ledger_group4_rows: " << confirmedPullback.portfolio.ledger.size() << "\n";
        std::cout << "trade_ledger_group5_rows: " << noDowntrendBreakout.portfolio.ledger.size() << "\n";
        const auto& b0 = baseline.portfolio;
        const auto& m0 = matrixOnly.portfolio;
        const auto& ms0 = matrixSentiment.portfolio;
        const auto& cp0 = confirmedPullback.portfolio;
        std::cout << "=== BTCUSDT OFFLINE PAPER BACKTEST ===\n"
                  << "data_source: repository_local_archives\n"
                  << "start_time_ms: " << startMs << "\n"
                  << "cutoff_local_data_ms: " << cutoff << "\n"
                  << "bars_15m: " << m15.candles.size() << "\n"
                  << "bars_1h: " << h1.candles.size() << "\n"
                  << "bars_4h: " << h4.candles.size() << "\n"
                  << "funding_events: " << funding.size() << "\n"
                  << "historical_sentiment_observations: " << sentimentSeries.size() << "\n"
                  << "sentiment_method: custom BTC five-factor rolling percentile, 90d warm-up, prior-only history\n"
                  << "mark_price_method: latest prior 1m mark-candle open proxy (max lag 120s)\n"
                  << "max_mark_price_lag_ms: " << maxOffsetMs << "\n"
                  << "uptrend_bars: " << matrixSentiment.uptrendBars << "\n"
                  << "downtrend_bars: " << matrixSentiment.downtrendBars << "\n"
                  << "range_bars: " << matrixSentiment.rangeBars << "\n"
                  << "unknown_bars: " << matrixSentiment.unknownBars << "\n"
                  << "comparison: three core groups plus two isolated strategy ablations; identical market data, costs and risk limits\n"
                  << "group1_baseline_no_matrix_no_sentiment_final_equity_usdt: " << b0.finalEquity << "\n"
                  << "group1_baseline_no_matrix_no_sentiment_net_return_pct: " << b0.totalReturn * 100.0 << "\n"
                  << "group1_baseline_no_matrix_no_sentiment_max_drawdown_pct: " << b0.maxDrawdown * 100.0 << "\n"
                  << "group1_baseline_no_matrix_no_sentiment_trades: " << b0.trades << "\n"
                  << "group1_baseline_no_matrix_no_sentiment_win_rate_pct: " << b0.winRate * 100.0 << "\n"
                  << "group1_baseline_no_matrix_no_sentiment_fees_usdt: " << b0.totalFees << "\n"
                  << "group1_baseline_no_matrix_no_sentiment_funding_usdt: " << b0.totalFunding << "\n"
                  << "group2_matrix_only_final_equity_usdt: " << m0.finalEquity << "\n"
                  << "group2_matrix_only_net_return_pct: " << m0.totalReturn * 100.0 << "\n"
                  << "group2_matrix_only_max_drawdown_pct: " << m0.maxDrawdown * 100.0 << "\n"
                  << "group2_matrix_only_trades: " << m0.trades << "\n"
                  << "group2_matrix_only_win_rate_pct: " << m0.winRate * 100.0 << "\n"
                  << "group2_matrix_only_fees_usdt: " << m0.totalFees << "\n"
                  << "group2_matrix_only_funding_usdt: " << m0.totalFunding << "\n"
                  << "group3_matrix_plus_sentiment_final_equity_usdt: " << ms0.finalEquity << "\n"
                  << "group3_matrix_plus_sentiment_net_return_pct: " << ms0.totalReturn * 100.0 << "\n"
                  << "group3_matrix_plus_sentiment_max_drawdown_pct: " << ms0.maxDrawdown * 100.0 << "\n"
                  << "group3_matrix_plus_sentiment_trades: " << ms0.trades << "\n"
                  << "group3_matrix_plus_sentiment_win_rate_pct: " << ms0.winRate * 100.0 << "\n"
                  << "group3_matrix_plus_sentiment_fees_usdt: " << ms0.totalFees << "\n"
                  << "group3_matrix_plus_sentiment_funding_usdt: " << ms0.totalFunding << "\n"
                  << "group4_confirmed_pullback_final_equity_usdt: " << cp0.finalEquity << "\n"
                  << "group4_confirmed_pullback_net_return_pct: " << cp0.totalReturn * 100.0 << "\n"
                  << "group4_confirmed_pullback_max_drawdown_pct: " << cp0.maxDrawdown * 100.0 << "\n"
                  << "group4_confirmed_pullback_trades: " << cp0.trades << "\n"
                  << "group4_confirmed_pullback_win_rate_pct: " << cp0.winRate * 100.0 << "\n"
                  << "group4_confirmed_pullback_fees_usdt: " << cp0.totalFees << "\n"
                  << "group4_confirmed_pullback_funding_usdt: " << cp0.totalFunding << "\n"
                  << "group5_no_downtrend_breakout_final_equity_usdt: " << noDowntrendBreakout.portfolio.finalEquity << "\n"
                  << "group5_no_downtrend_breakout_net_return_pct: " << noDowntrendBreakout.portfolio.totalReturn * 100.0 << "\n"
                  << "group5_no_downtrend_breakout_max_drawdown_pct: " << noDowntrendBreakout.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group5_no_downtrend_breakout_trades: " << noDowntrendBreakout.portfolio.trades << "\n"
                  << "group5_no_downtrend_breakout_win_rate_pct: " << noDowntrendBreakout.portfolio.winRate * 100.0 << "\n"
                  << "group5_no_downtrend_breakout_fees_usdt: " << noDowntrendBreakout.portfolio.totalFees << "\n"
                  << "group5_no_downtrend_breakout_funding_usdt: " << noDowntrendBreakout.portfolio.totalFunding << "\n"
                  << "group6_no_uptrend_pullback_final_equity_usdt: " << noUptrendPullback.portfolio.finalEquity << "\n"
                  << "group6_no_uptrend_pullback_net_return_pct: " << noUptrendPullback.portfolio.totalReturn * 100.0 << "\n"
                  << "group6_no_uptrend_pullback_max_drawdown_pct: " << noUptrendPullback.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group6_no_uptrend_pullback_trades: " << noUptrendPullback.portfolio.trades << "\n"
                  << "group6_no_uptrend_pullback_win_rate_pct: " << noUptrendPullback.portfolio.winRate * 100.0 << "\n"
                  << "group6_no_uptrend_pullback_fees_usdt: " << noUptrendPullback.portfolio.totalFees << "\n"
                  << "group6_no_uptrend_pullback_funding_usdt: " << noUptrendPullback.portfolio.totalFunding << "\n"
                  << "group7_no_range_mean_reversion_final_equity_usdt: " << noRangeMeanReversion.portfolio.finalEquity << "\n"
                  << "group7_no_range_mean_reversion_net_return_pct: " << noRangeMeanReversion.portfolio.totalReturn * 100.0 << "\n"
                  << "group7_no_range_mean_reversion_max_drawdown_pct: " << noRangeMeanReversion.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group7_no_range_mean_reversion_trades: " << noRangeMeanReversion.portfolio.trades << "\n"
                  << "group7_no_range_mean_reversion_win_rate_pct: " << noRangeMeanReversion.portfolio.winRate * 100.0 << "\n"
                  << "group7_no_range_mean_reversion_fees_usdt: " << noRangeMeanReversion.portfolio.totalFees << "\n"
                  << "group7_no_range_mean_reversion_funding_usdt: " << noRangeMeanReversion.portfolio.totalFunding << "\n"
                  << "group8_cost_stress_1p5_final_equity_usdt: " << costStress15.portfolio.finalEquity << "\n"
                  << "group8_cost_stress_1p5_net_return_pct: " << costStress15.portfolio.totalReturn * 100.0 << "\n"
                  << "group8_cost_stress_1p5_max_drawdown_pct: " << costStress15.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group8_cost_stress_1p5_trades: " << costStress15.portfolio.trades << "\n"
                  << "group8_cost_stress_1p5_win_rate_pct: " << costStress15.portfolio.winRate * 100.0 << "\n"
                  << "group8_cost_stress_1p5_fees_usdt: " << costStress15.portfolio.totalFees << "\n"
                  << "group8_cost_stress_1p5_funding_usdt: " << costStress15.portfolio.totalFunding << "\n"
                  << "group9_cost_stress_2x_final_equity_usdt: " << costStress2.portfolio.finalEquity << "\n"
                  << "group9_cost_stress_2x_net_return_pct: " << costStress2.portfolio.totalReturn * 100.0 << "\n"
                  << "group9_cost_stress_2x_max_drawdown_pct: " << costStress2.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group9_cost_stress_2x_trades: " << costStress2.portfolio.trades << "\n"
                  << "group9_cost_stress_2x_win_rate_pct: " << costStress2.portfolio.winRate * 100.0 << "\n"
                  << "group9_cost_stress_2x_fees_usdt: " << costStress2.portfolio.totalFees << "\n"
                  << "group9_cost_stress_2x_funding_usdt: " << costStress2.portfolio.totalFunding << "\n"
                  << "group10_sentiment_available_downtrend_pullback_final_equity_usdt: " << sentimentAvailableDowntrendPullback.portfolio.finalEquity << "\n"
                  << "group10_sentiment_available_downtrend_pullback_net_return_pct: " << sentimentAvailableDowntrendPullback.portfolio.totalReturn * 100.0 << "\n"
                  << "group10_sentiment_available_downtrend_pullback_max_drawdown_pct: " << sentimentAvailableDowntrendPullback.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group10_sentiment_available_downtrend_pullback_trades: " << sentimentAvailableDowntrendPullback.portfolio.trades << "\n"
                  << "group10_sentiment_available_downtrend_pullback_win_rate_pct: " << sentimentAvailableDowntrendPullback.portfolio.winRate * 100.0 << "\n"
                  << "group10_sentiment_available_downtrend_pullback_fees_usdt: " << sentimentAvailableDowntrendPullback.portfolio.totalFees << "\n"
                  << "group10_sentiment_available_downtrend_pullback_funding_usdt: " << sentimentAvailableDowntrendPullback.portfolio.totalFunding << "\n"
                  << "group11_greed_downtrend_pullback_final_equity_usdt: " << greedDowntrendPullback.portfolio.finalEquity << "\n"
                  << "group11_greed_downtrend_pullback_net_return_pct: " << greedDowntrendPullback.portfolio.totalReturn * 100.0 << "\n"
                  << "group11_greed_downtrend_pullback_max_drawdown_pct: " << greedDowntrendPullback.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group11_greed_downtrend_pullback_trades: " << greedDowntrendPullback.portfolio.trades << "\n"
                  << "group11_greed_downtrend_pullback_win_rate_pct: " << greedDowntrendPullback.portfolio.winRate * 100.0 << "\n"
                  << "group11_greed_downtrend_pullback_fees_usdt: " << greedDowntrendPullback.portfolio.totalFees << "\n"
                  << "group11_greed_downtrend_pullback_funding_usdt: " << greedDowntrendPullback.portfolio.totalFunding << "\n"
                  << "group12_greed_filter_cost_1p5_final_equity_usdt: " << greedCostStress15.portfolio.finalEquity << "\n"
                  << "group12_greed_filter_cost_1p5_net_return_pct: " << greedCostStress15.portfolio.totalReturn * 100.0 << "\n"
                  << "group12_greed_filter_cost_1p5_max_drawdown_pct: " << greedCostStress15.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group12_greed_filter_cost_1p5_trades: " << greedCostStress15.portfolio.trades << "\n"
                  << "group12_greed_filter_cost_1p5_win_rate_pct: " << greedCostStress15.portfolio.winRate * 100.0 << "\n"
                  << "group12_greed_filter_cost_1p5_fees_usdt: " << greedCostStress15.portfolio.totalFees << "\n"
                  << "group12_greed_filter_cost_1p5_funding_usdt: " << greedCostStress15.portfolio.totalFunding << "\n"
                  << "group13_greed_filter_cost_2x_final_equity_usdt: " << greedCostStress2.portfolio.finalEquity << "\n"
                  << "group13_greed_filter_cost_2x_net_return_pct: " << greedCostStress2.portfolio.totalReturn * 100.0 << "\n"
                  << "group13_greed_filter_cost_2x_max_drawdown_pct: " << greedCostStress2.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group13_greed_filter_cost_2x_trades: " << greedCostStress2.portfolio.trades << "\n"
                  << "group13_greed_filter_cost_2x_win_rate_pct: " << greedCostStress2.portfolio.winRate * 100.0 << "\n"
                  << "group13_greed_filter_cost_2x_fees_usdt: " << greedCostStress2.portfolio.totalFees << "\n"
                  << "group13_greed_filter_cost_2x_funding_usdt: " << greedCostStress2.portfolio.totalFunding << "\n"
                  << "group14_fee_only_1p5_final_equity_usdt: " << greedFeeOnly15.portfolio.finalEquity << "\n"
                  << "group14_fee_only_1p5_net_return_pct: " << greedFeeOnly15.portfolio.totalReturn * 100.0 << "\n"
                  << "group14_fee_only_1p5_max_drawdown_pct: " << greedFeeOnly15.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group14_fee_only_1p5_trades: " << greedFeeOnly15.portfolio.trades << "\n"
                  << "group14_fee_only_1p5_fees_usdt: " << greedFeeOnly15.portfolio.totalFees << "\n"
                  << "group14_fee_only_1p5_funding_usdt: " << greedFeeOnly15.portfolio.totalFunding << "\n"
                  << "group15_slippage_only_1p5_final_equity_usdt: " << greedSlippageOnly15.portfolio.finalEquity << "\n"
                  << "group15_slippage_only_1p5_net_return_pct: " << greedSlippageOnly15.portfolio.totalReturn * 100.0 << "\n"
                  << "group15_slippage_only_1p5_max_drawdown_pct: " << greedSlippageOnly15.portfolio.maxDrawdown * 100.0 << "\n"
                  << "group15_slippage_only_1p5_trades: " << greedSlippageOnly15.portfolio.trades << "\n"
                  << "group15_slippage_only_1p5_fees_usdt: " << greedSlippageOnly15.portfolio.totalFees << "\n"
                  << "group15_slippage_only_1p5_funding_usdt: " << greedSlippageOnly15.portfolio.totalFunding << "\n"
                  << "wfo_folds: " << matrixSentimentWalkForward.folds << "\n"
                  << "group1_wfo_final_equity_usdt: " << baselineWalkForward.finalEquity << "\n"
                  << "group1_wfo_net_return_pct: " << baselineWalkForward.totalReturn * 100.0 << "\n"
                  << "group1_wfo_max_fold_drawdown_pct: " << baselineWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group1_wfo_trades: " << baselineWalkForward.trades << "\n"
                  << "group1_wfo_fees_usdt: " << baselineWalkForward.fees << "\n"
                  << "group1_wfo_funding_usdt: " << baselineWalkForward.funding << "\n"
                  << "group2_wfo_final_equity_usdt: " << matrixOnlyWalkForward.finalEquity << "\n"
                  << "group2_wfo_net_return_pct: " << matrixOnlyWalkForward.totalReturn * 100.0 << "\n"
                  << "group2_wfo_max_fold_drawdown_pct: " << matrixOnlyWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group2_wfo_trades: " << matrixOnlyWalkForward.trades << "\n"
                  << "group2_wfo_fees_usdt: " << matrixOnlyWalkForward.fees << "\n"
                  << "group2_wfo_funding_usdt: " << matrixOnlyWalkForward.funding << "\n"
                  << "group3_wfo_final_equity_usdt: " << matrixSentimentWalkForward.finalEquity << "\n"
                  << "group3_wfo_net_return_pct: " << matrixSentimentWalkForward.totalReturn * 100.0 << "\n"
                  << "group3_wfo_max_fold_drawdown_pct: " << matrixSentimentWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group3_wfo_trades: " << matrixSentimentWalkForward.trades << "\n"
                  << "group3_wfo_fees_usdt: " << matrixSentimentWalkForward.fees << "\n"
                  << "group3_wfo_funding_usdt: " << matrixSentimentWalkForward.funding << "\n"
                  << "group4_wfo_final_equity_usdt: " << confirmedPullbackWalkForward.finalEquity << "\n"
                  << "group4_wfo_net_return_pct: " << confirmedPullbackWalkForward.totalReturn * 100.0 << "\n"
                  << "group4_wfo_max_fold_drawdown_pct: " << confirmedPullbackWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group4_wfo_trades: " << confirmedPullbackWalkForward.trades << "\n"
                  << "group4_wfo_fees_usdt: " << confirmedPullbackWalkForward.fees << "\n"
                  << "group4_wfo_funding_usdt: " << confirmedPullbackWalkForward.funding << "\n"
                  << "group5_wfo_final_equity_usdt: " << noDowntrendBreakoutWalkForward.finalEquity << "\n"
                  << "group5_wfo_net_return_pct: " << noDowntrendBreakoutWalkForward.totalReturn * 100.0 << "\n"
                  << "group5_wfo_max_fold_drawdown_pct: " << noDowntrendBreakoutWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group5_wfo_trades: " << noDowntrendBreakoutWalkForward.trades << "\n"
                  << "group5_wfo_fees_usdt: " << noDowntrendBreakoutWalkForward.fees << "\n"
                  << "group5_wfo_funding_usdt: " << noDowntrendBreakoutWalkForward.funding << "\n"
                  << "group6_wfo_final_equity_usdt: " << noUptrendPullbackWalkForward.finalEquity << "\n"
                  << "group6_wfo_net_return_pct: " << noUptrendPullbackWalkForward.totalReturn * 100.0 << "\n"
                  << "group6_wfo_max_fold_drawdown_pct: " << noUptrendPullbackWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group6_wfo_trades: " << noUptrendPullbackWalkForward.trades << "\n"
                  << "group6_wfo_fees_usdt: " << noUptrendPullbackWalkForward.fees << "\n"
                  << "group6_wfo_funding_usdt: " << noUptrendPullbackWalkForward.funding << "\n"
                  << "group7_wfo_final_equity_usdt: " << noRangeMeanReversionWalkForward.finalEquity << "\n"
                  << "group7_wfo_net_return_pct: " << noRangeMeanReversionWalkForward.totalReturn * 100.0 << "\n"
                  << "group7_wfo_max_fold_drawdown_pct: " << noRangeMeanReversionWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group7_wfo_trades: " << noRangeMeanReversionWalkForward.trades << "\n"
                  << "group7_wfo_fees_usdt: " << noRangeMeanReversionWalkForward.fees << "\n"
                  << "group7_wfo_funding_usdt: " << noRangeMeanReversionWalkForward.funding << "\n"
                  << "group8_wfo_final_equity_usdt: " << costStress15WalkForward.finalEquity << "\n"
                  << "group8_wfo_net_return_pct: " << costStress15WalkForward.totalReturn * 100.0 << "\n"
                  << "group8_wfo_max_fold_drawdown_pct: " << costStress15WalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group8_wfo_trades: " << costStress15WalkForward.trades << "\n"
                  << "group8_wfo_fees_usdt: " << costStress15WalkForward.fees << "\n"
                  << "group8_wfo_funding_usdt: " << costStress15WalkForward.funding << "\n"
                  << "group9_wfo_final_equity_usdt: " << costStress2WalkForward.finalEquity << "\n"
                  << "group9_wfo_net_return_pct: " << costStress2WalkForward.totalReturn * 100.0 << "\n"
                  << "group9_wfo_max_fold_drawdown_pct: " << costStress2WalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group9_wfo_trades: " << costStress2WalkForward.trades << "\n"
                  << "group9_wfo_fees_usdt: " << costStress2WalkForward.fees << "\n"
                  << "group9_wfo_funding_usdt: " << costStress2WalkForward.funding << "\n"
                  << "group10_wfo_final_equity_usdt: " << sentimentAvailableDowntrendPullbackWalkForward.finalEquity << "\n"
                  << "group10_wfo_net_return_pct: " << sentimentAvailableDowntrendPullbackWalkForward.totalReturn * 100.0 << "\n"
                  << "group10_wfo_max_fold_drawdown_pct: " << sentimentAvailableDowntrendPullbackWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group10_wfo_trades: " << sentimentAvailableDowntrendPullbackWalkForward.trades << "\n"
                  << "group10_wfo_fees_usdt: " << sentimentAvailableDowntrendPullbackWalkForward.fees << "\n"
                  << "group10_wfo_funding_usdt: " << sentimentAvailableDowntrendPullbackWalkForward.funding << "\n"
                  << "group11_wfo_final_equity_usdt: " << greedDowntrendPullbackWalkForward.finalEquity << "\n"
                  << "group11_wfo_net_return_pct: " << greedDowntrendPullbackWalkForward.totalReturn * 100.0 << "\n"
                  << "group11_wfo_max_fold_drawdown_pct: " << greedDowntrendPullbackWalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group11_wfo_trades: " << greedDowntrendPullbackWalkForward.trades << "\n"
                  << "group11_wfo_fees_usdt: " << greedDowntrendPullbackWalkForward.fees << "\n"
                  << "group11_wfo_funding_usdt: " << greedDowntrendPullbackWalkForward.funding << "\n"
                  << "group12_wfo_final_equity_usdt: " << greedCostStress15WalkForward.finalEquity << "\n"
                  << "group12_wfo_net_return_pct: " << greedCostStress15WalkForward.totalReturn * 100.0 << "\n"
                  << "group12_wfo_max_fold_drawdown_pct: " << greedCostStress15WalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group12_wfo_trades: " << greedCostStress15WalkForward.trades << "\n"
                  << "group12_wfo_fees_usdt: " << greedCostStress15WalkForward.fees << "\n"
                  << "group12_wfo_funding_usdt: " << greedCostStress15WalkForward.funding << "\n"
                  << "group13_wfo_final_equity_usdt: " << greedCostStress2WalkForward.finalEquity << "\n"
                  << "group13_wfo_net_return_pct: " << greedCostStress2WalkForward.totalReturn * 100.0 << "\n"
                  << "group13_wfo_max_fold_drawdown_pct: " << greedCostStress2WalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group13_wfo_trades: " << greedCostStress2WalkForward.trades << "\n"
                  << "group13_wfo_fees_usdt: " << greedCostStress2WalkForward.fees << "\n"
                  << "group13_wfo_funding_usdt: " << greedCostStress2WalkForward.funding << "\n"
                  << "group14_wfo_final_equity_usdt: " << greedFeeOnly15WalkForward.finalEquity << "\n"
                  << "group14_wfo_net_return_pct: " << greedFeeOnly15WalkForward.totalReturn * 100.0 << "\n"
                  << "group14_wfo_max_fold_drawdown_pct: " << greedFeeOnly15WalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group14_wfo_trades: " << greedFeeOnly15WalkForward.trades << "\n"
                  << "group14_wfo_fees_usdt: " << greedFeeOnly15WalkForward.fees << "\n"
                  << "group14_wfo_funding_usdt: " << greedFeeOnly15WalkForward.funding << "\n"
                  << "group15_wfo_final_equity_usdt: " << greedSlippageOnly15WalkForward.finalEquity << "\n"
                  << "group15_wfo_net_return_pct: " << greedSlippageOnly15WalkForward.totalReturn * 100.0 << "\n"
                  << "group15_wfo_max_fold_drawdown_pct: " << greedSlippageOnly15WalkForward.maxFoldDrawdown * 100.0 << "\n"
                  << "group15_wfo_trades: " << greedSlippageOnly15WalkForward.trades << "\n"
                  << "group15_wfo_fees_usdt: " << greedSlippageOnly15WalkForward.fees << "\n"
                  << "group15_wfo_funding_usdt: " << greedSlippageOnly15WalkForward.funding << "\n"
                  << "group16_range_candle_confirmed_wfo_net_return_pct: " << group16RangeCandleConfirmed.totalReturn * 100.0 << "\n"
                  << "group16_range_candle_confirmed_wfo_max_fold_drawdown_pct: " << group16RangeCandleConfirmed.maxFoldDrawdown * 100.0 << "\n"
                  << "group16_range_candle_confirmed_wfo_trades: " << group16RangeCandleConfirmed.trades << "\n"
                  << "group17_range_candle_confirmed_wfo_net_return_pct: " << group17RangeCandleConfirmed.totalReturn * 100.0 << "\n"
                  << "group17_range_candle_confirmed_wfo_max_fold_drawdown_pct: " << group17RangeCandleConfirmed.maxFoldDrawdown * 100.0 << "\n"
                  << "group17_range_candle_confirmed_wfo_trades: " << group17RangeCandleConfirmed.trades << "\n"
                  << "wfo_window: 6 months train / 1 month test, rolling OOS\n";
        return 0;
    }
};

} // namespace research
