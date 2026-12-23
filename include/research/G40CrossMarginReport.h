#pragma once

#include "research/G40CrossMarginShortBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <string>
#include <vector>

namespace research {

class G40CrossMarginReport {
public:
    static bool write(const std::string& directory,
                      const market::KlineSeries& bars,
                      const market::KlineSeries& markBars,
                      const G40CrossMarginBacktestResult& result,
                      std::string* error = nullptr) {
        if (!result.valid || !result.execution.valid ||
            bars.candles.size() != result.execution.minutes.size() ||
            markBars.candles.size() != bars.candles.size() ||
            markBars.symbol != bars.symbol || markBars.interval != "1m") {
            setError(error, "invalid_g40_report_input");
            return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec) { setError(error, "cannot_create_g40_report_directory"); return false; }

        const auto path = [&](const char* name) {
            return (std::filesystem::path(directory) / name).string();
        };
        std::ofstream trades(path("G40_trades.csv"));
        std::ofstream signals(path("G40_signals_15m.csv"));
        std::ofstream minute(path("G40_margin_minutes.csv"));
        std::ofstream priceBars(path("G40_price_bars_1m.csv"));
        std::ofstream periods(path("G40_monthly_breakdown.csv"));
        std::ofstream quarters(path("G40_quarterly_breakdown.csv"));
        std::ofstream years(path("G40_yearly_breakdown.csv"));
        std::ofstream daily(path("G40_daily_equity.csv"));
        std::ofstream summary(path("G40_summary.txt"));
        if (!trades || !signals || !minute || !priceBars || !periods || !quarters || !years || !daily || !summary) {
            setError(error, "cannot_open_g40_report_output");
            return false;
        }
        trades << "order_id,entry_time_ms,exit_time_ms,entry_bar,exit_bar,quantity,target_notional,approved_notional,entry_price,exit_price,stop_price,stop_risk_usdt,entry_slippage_usdt,exit_slippage_usdt,total_slippage_usdt,initial_margin,actual_gross_leverage,liquidation_price_at_entry,gross_pnl,entry_fee,exit_fee,liquidation_fee,funding,net_pnl,exit_reason\n";
        trades << std::setprecision(15);
        signals << "signal_close_time_ms,signal_close,stop_price,target_price,risk_multiplier,strategy_atr,h1_fast_ema,h1_slow_ema,h4_fast_ema,h4_slow_ema,h1_bearish,h4_bearish,breakout_distance_atr,stop_distance_atr,weekly_momentum_4w_pct,weekly_momentum_12w_pct,weekly_gate_passed\n";
        signals << std::setprecision(15);
        for (const auto& s : result.shortSignalDiagnostics) {
            signals << s.signalCloseTimeMs << ',' << s.signalClose << ','
                    << s.stopPrice << ',' << s.targetPrice << ','
                    << s.riskMultiplier << ',' << s.strategyAtr << ','
                    << s.h1FastEma << ',' << s.h1SlowEma << ','
                    << s.h4FastEma << ',' << s.h4SlowEma << ','
                    << (s.h1FastEma < s.h1SlowEma ? 1 : 0) << ','
                    << (s.h4FastEma < s.h4SlowEma ? 1 : 0) << ','
                    << s.breakoutDistanceAtr << ',' << s.stopDistanceAtr << ','
                    << s.weeklyMomentum4 * 100.0 << ','
                    << s.weeklyMomentum12 * 100.0 << ','
                    << (s.weeklyGatePassed ? 1 : 0) << '\n';
        }
        for (const auto& t : result.execution.trades) {
            if (t.entryBar >= bars.candles.size() || t.exitBar >= bars.candles.size()) {
                setError(error, "g40_trade_bar_out_of_range"); return false;
            }
            trades << t.orderId << ',' << bars.candles[t.entryBar].openTimeMs << ','
                   << bars.candles[t.exitBar].closeTimeMs << ',' << t.entryBar << ','
                   << t.exitBar << ',' << t.quantity << ',' << t.targetNotional << ','
                   << t.approvedNotional << ',' << t.entryPrice << ',' << t.exitPrice << ','
                   << t.stopPrice << ',' << t.stopRiskUsdt << ','
                   << t.entrySlippageUsdt << ',' << t.exitSlippageUsdt << ','
                   << t.totalSlippageUsdt << ',' << t.initialMargin << ','
                   << t.actualGrossLeverage << ',' << t.liquidationPriceAtEntry << ','
                   << t.grossPnl << ',' << t.entryFee << ',' << t.exitFee << ','
                   << t.liquidationFee << ',' << t.funding << ',' << t.netPnl << ','
                   << t.exitReason << '\n';
        }
        minute << "timestamp_ms,mark_price,mark_price_available,wallet_balance,margin_balance,maintenance_margin,available_balance,margin_ratio,liquidation_price,in_position,liquidation_triggered\n";
        minute << std::setprecision(15);
        priceBars << "timestamp_ms,trade_open,trade_high,trade_low,trade_close,mark_open,mark_high,mark_low,mark_close,mark_price_available,equity,liquidation_price,in_position,liquidation_triggered\n";
        priceBars << std::setprecision(15);
        daily << "date,timestamp_ms,mark_price,mark_price_available,wallet_balance,equity,maintenance_margin,available_balance,margin_ratio,liquidation_price,in_position\n";
        daily << std::setprecision(15);
        for (std::size_t i = 0; i < result.execution.minutes.size(); ++i) {
            const auto& m = result.execution.minutes[i];
            const auto& trade = bars.candles[i];
            const auto& mark = markBars.candles[i];
            if (trade.openTimeMs != mark.openTimeMs ||
                trade.closeTimeMs != mark.closeTimeMs ||
                m.timestampMs != trade.closeTimeMs) {
                setError(error, "g40_price_bar_timeline_mismatch");
                return false;
            }
            minute << m.timestampMs << ',' << m.markPrice << ',' << (m.markPriceAvailable ? 1 : 0) << ',' << m.walletBalance << ','
                   << m.marginBalance << ',' << m.maintenanceMargin << ','
                   << m.availableBalance << ',' << m.marginRatio << ','
                   << m.liquidationPrice << ',' << (m.inPosition ? 1 : 0) << ','
                   << (m.liquidationTriggered ? 1 : 0) << '\n';
            const double equity = m.inPosition ? m.marginBalance : m.walletBalance;
            priceBars << trade.openTimeMs << ',' << trade.open << ',' << trade.high << ','
                      << trade.low << ',' << trade.close << ',';
            if (m.markPriceAvailable)
                priceBars << mark.open << ',' << mark.high << ',' << mark.low << ',' << mark.close;
            else
                priceBars << ",,,";
            priceBars << ',' << (m.markPriceAvailable ? 1 : 0) << ',' << equity << ','
                      << m.liquidationPrice << ',' << (m.inPosition ? 1 : 0) << ','
                      << (m.liquidationTriggered ? 1 : 0) << '\n';
        }

        struct Period {
            std::size_t trades = 0, wins = 0, liquidations = 0;
            double net = 0.0, gross = 0.0, fees = 0.0, funding = 0.0;
            double startEquity = 0.0, endEquity = 0.0;
            bool initialized = false;
        };
        std::map<std::string, Period> months, quarterMap, yearMap;
        const auto keysAt = [](std::int64_t timestampMs,
                               std::string& month, std::string& quarter,
                               std::string& year) {
            const std::time_t seconds = static_cast<std::time_t>(timestampMs / 1000);
            std::tm utc{};
#if defined(_WIN32)
            if (gmtime_s(&utc, &seconds) != 0) return false;
#else
            if (gmtime_r(&seconds, &utc) == nullptr) return false;
#endif
            char monthKey[8]{}, quarterKey[8]{}, yearKey[8]{};
            std::strftime(monthKey, sizeof(monthKey), "%Y-%m", &utc);
            std::strftime(yearKey, sizeof(yearKey), "%Y", &utc);
            std::snprintf(quarterKey, sizeof(quarterKey), "%04d-Q%d",
                          utc.tm_year + 1900, utc.tm_mon / 3 + 1);
            month = monthKey;
            quarter = quarterKey;
            year = yearKey;
            return true;
        };

        // Equity boundaries are marked to market from every minute snapshot,
        // so an open position crossing a month boundary is not omitted.
        for (std::size_t i = 0; i < result.execution.minutes.size(); ++i) {
            const auto& m = result.execution.minutes[i];
            if (m.timestampMs != bars.candles[i].closeTimeMs) {
                setError(error, "g40_minute_report_timeline_mismatch");
                return false;
            }
            std::string month, quarter, year;
            if (!keysAt(m.timestampMs, month, quarter, year)) {
                setError(error, "cannot_format_g40_minute_period");
                return false;
            }
            const double equity = m.inPosition ? m.marginBalance : m.walletBalance;
            const auto updateBoundary = [&](Period& p) {
                if (!p.initialized) {
                    p.initialized = true;
                    p.startEquity = equity;
                }
                p.endEquity = equity;
            };
            updateBoundary(months[month]);
            updateBoundary(quarterMap[quarter]);
            updateBoundary(yearMap[year]);
        }

        for (const auto& t : result.execution.trades) {
            if (t.exitBar >= bars.candles.size()) {
                setError(error, "g40_trade_exit_bar_out_of_range");
                return false;
            }
            std::string month, quarter, year;
            if (!keysAt(bars.candles[t.exitBar].closeTimeMs, month, quarter, year)) {
                setError(error, "cannot_format_g40_trade_period");
                return false;
            }
            const auto addTrade = [&](Period& p) {
                ++p.trades;
                if (t.netPnl > 0.0) ++p.wins;
                if (t.exitReason == "cross_margin_liquidation") ++p.liquidations;
                p.net += t.netPnl;
                p.gross += t.grossPnl;
                p.fees += t.entryFee + t.exitFee + t.liquidationFee;
                p.funding += t.funding;
            };
            addTrade(months[month]);
            addTrade(quarterMap[quarter]);
            addTrade(yearMap[year]);
        }
        std::map<std::string, const G40CrossMarginMinute*> dailyLast;
        for (const auto& m : result.execution.minutes) {
            const std::time_t seconds = static_cast<std::time_t>(m.timestampMs / 1000);
            std::tm utc{};
#if defined(_WIN32)
            if (gmtime_s(&utc, &seconds) != 0) {
                setError(error, "cannot_format_g40_daily_equity");
                return false;
            }
#else
            if (gmtime_r(&seconds, &utc) == nullptr) {
                setError(error, "cannot_format_g40_daily_equity");
                return false;
            }
#endif
            char date[11]{};
            std::strftime(date, sizeof(date), "%Y-%m-%d", &utc);
            dailyLast[date] = &m;
        }
        for (const auto& item : dailyLast) {
            const auto& m = *item.second;
            const double equity = m.inPosition ? m.marginBalance : m.walletBalance;
            daily << item.first << ',' << m.timestampMs << ',' << m.markPrice << ','
                  << (m.markPriceAvailable ? 1 : 0) << ',' << m.walletBalance << ','
                  << equity << ',' << m.maintenanceMargin << ','
                  << m.availableBalance << ',' << m.marginRatio << ','
                  << m.liquidationPrice << ',' << (m.inPosition ? 1 : 0) << '\n';
        }

        const auto writePeriods = [](std::ostream& out,
                                      const std::map<std::string, Period>& values) {
            out << std::setprecision(15);
            out << "period,trades,wins,liquidations,start_equity_usdt,end_equity_usdt,realized_net_pnl_usdt,return_pct,gross_pnl_usdt,fees_usdt,funding_usdt\n";
            for (const auto& item : values) {
                const auto& p = item.second;
                const double ret = p.startEquity > 0.0
                    ? (p.endEquity / p.startEquity - 1.0) * 100.0 : 0.0;
                out << item.first << ',' << p.trades << ',' << p.wins << ','
                    << p.liquidations << ',' << p.startEquity << ',' << p.endEquity
                    << ',' << p.net << ',' << ret << ',' << p.gross << ','
                    << p.fees << ',' << p.funding << '\n';
            }
        };
        writePeriods(periods, months);
        writePeriods(quarters, quarterMap);
        writePeriods(years, yearMap);
        summary << std::setprecision(15)
                << "initial_wallet_usdt=" << result.execution.initialWalletBalance << '\n'
                << "max_stop_risk_fraction=" << result.execution.maxStopRiskFraction << '\n'
                << "weekly_12w_bearish_gate_enabled=" << (result.weekly12GateEnabled ? 1 : 0) << '\n'
                << "weekly_4w_and_12w_bearish_gate_enabled=" << (result.weekly4And12GateEnabled ? 1 : 0) << '\n'
                << "macro_gate_rejected_signals=" << result.macroGateRejectedSignals << '\n'
                << "weekly_history_unavailable_signals=" << result.weeklyHistoryUnavailableSignals << '\n'
                << "weekly_positive_momentum_rejected_signals=" << result.weeklyPositiveMomentumRejectedSignals << '\n'
                << "final_wallet_usdt=" << result.execution.finalWalletBalance << '\n'
                << "net_pnl_usdt=" << result.execution.finalWalletBalance -
                    result.execution.initialWalletBalance << '\n'
                << "net_return_pct=" << (result.execution.finalWalletBalance /
                    result.execution.initialWalletBalance - 1.0) * 100.0 << '\n'
                << "max_drawdown_pct=" << result.execution.maxDrawdown * 100.0 << '\n'
                << "unavailable_official_mark_price_minutes=" << result.unavailableMarkPriceMinutes << '\n'
                << "source_g9_short_signals=" << result.sourceG9ShortSignals << '\n'
                << "signal_diagnostics_rows=" << result.shortSignalDiagnostics.size() << '\n'

                << "adapter_short_orders=" << result.adapterShortOrders << '\n'
                << "accepted_entries=" << result.execution.acceptedEntries << '\n'
                << "rejected_entries=" << result.execution.rejectedEntries << '\n'
                << "closed_trades=" << result.execution.trades.size() << '\n'
                << "liquidations=" << result.execution.liquidationCount << '\n'
                << "bankrupt=" << (result.execution.bankrupt ? 1 : 0) << '\n'
                << "bankruptcy_deficit_usdt=" << result.execution.bankruptcyDeficit << '\n'
                << "fees_usdt=" << result.execution.totalFees << '\n'
                << "funding_usdt=" << result.execution.totalFunding << '\n'
                << "liquidation_fees_usdt=" << result.execution.totalLiquidationFees << '\n';
        if (!trades || !signals || !minute || !priceBars || !periods || !quarters || !years || !daily || !summary) {
            setError(error, "failed_writing_g40_reports"); return false;
        }
        if (error) error->clear();
        return true;
    }

private:
    static void setError(std::string* error, const char* value) {
        if (error) *error = value;
    }
};

} // namespace research
