#include "research/PortfolioBacktestEngine.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace research {
namespace {
struct Position {
    bool open = false;
    TradeSide side = TradeSide::Long;
    double qty = 0.0;
    double entry = 0.0;
    double stop = 0.0;
    double target = 0.0;
    std::int64_t entryTime = 0;
    double entryFee = 0.0;
    double funding = 0.0;
};

double adversePrice(double price, TradeSide side, bool isEntry, double bps) {
    const double direction = static_cast<int>(side);
    const double sign = isEntry ? direction : -direction;
    return price * (1.0 + sign * bps / 10000.0);
}
}

PortfolioBacktestEngine::PortfolioBacktestEngine(PortfolioBacktestConfig config)
    : config_(config) {}

PortfolioBacktestResult PortfolioBacktestEngine::run(
    const market::KlineSeries& series,
    const market::FundingRateSeries& funding,
    const std::vector<BacktestSignal>& signals) const {
    PortfolioBacktestResult out;
    out.initialBalance = config_.initialBalance;
    out.finalBalance = config_.initialBalance;

    if (!series.isValid() || series.interval.empty() ||
        signals.size() != series.candles.size() ||
        !std::isfinite(config_.initialBalance) || config_.initialBalance <= 0.0 ||
        !std::isfinite(config_.riskFraction) || config_.riskFraction <= 0.0 ||
        config_.riskFraction > 1.0 ||
        !std::isfinite(config_.maxLeverage) || config_.maxLeverage <= 0.0 ||
        !std::isfinite(config_.takerFeeRate) || config_.takerFeeRate < 0.0 ||
        !std::isfinite(config_.slippageBps) || config_.slippageBps < 0.0) {
        out.error = "invalid input series, signals, or backtest configuration";
        return out;
    }
    if (!funding.rates.empty() && (!funding.isValid() || funding.symbol != series.symbol)) {
        out.error = "invalid funding-rate series";
        return out;
    }

    double balance = config_.initialBalance;
    double peak = balance;
    Position position;
    std::size_t fundingIndex = 0;

    auto closePosition = [&](const market::Candle& candle, double rawPrice,
                             const std::string& reason) {
        const double exitPrice = adversePrice(rawPrice, position.side, false, config_.slippageBps);
        const double exitNotional = position.qty * exitPrice;
        const double exitFee = exitNotional * config_.takerFeeRate;
        const double direction = static_cast<double>(static_cast<int>(position.side));
        const double gross = direction * position.qty * (exitPrice - position.entry);
        const double fees = position.entryFee + exitFee;
        const double net = gross - fees + position.funding;
        balance += gross - exitFee;
        BacktestTrade trade;
        trade.side = position.side;
        trade.entryTimeMs = position.entryTime;
        trade.exitTimeMs = candle.closeTimeMs;
        trade.entryPrice = position.entry;
        trade.exitPrice = exitPrice;
        trade.quantity = position.qty;
        trade.grossPnl = gross;
        trade.fees = fees;
        trade.funding = position.funding;
        trade.netPnl = net;
        trade.exitReason = reason;
        out.tradeLog.push_back(trade);
        out.totalFees += fees;
        out.totalFunding += position.funding;
        position = {};
    };

    for (std::size_t i = 0; i < series.candles.size(); ++i) {
        const auto& candle = series.candles[i];

        // A signal from the previous fully closed candle is filled at this candle's open.
        if (!position.open && i > 0 && signals[i - 1].valid) {
            const auto& signal = signals[i - 1];
            const auto side = signal.side;
            const double entry = adversePrice(candle.open, side, true, config_.slippageBps);
            const double stop = signal.stopLossPrice;
            const double target = signal.takeProfitPrice;
            const bool levelsValid = side == TradeSide::Long
                ? (stop > 0.0 && stop < entry && target > entry)
                : (stop > entry && target > 0.0 && target < entry);
            if (levelsValid && balance > 0.0) {
                const double riskBudget = balance * config_.riskFraction;
                const double riskPerUnit = std::abs(entry - stop);
                const double estimatedCostPerUnit = entry * config_.takerFeeRate +
                    stop * config_.takerFeeRate +
                    (entry + stop) * config_.slippageBps / 10000.0;
                const double qtyByRisk = riskBudget / (riskPerUnit + estimatedCostPerUnit);
                const double qtyByLeverage = balance * config_.maxLeverage / entry;
                const double qty = std::min(qtyByRisk, qtyByLeverage);
                const double entryFee = qty * entry * config_.takerFeeRate;
                if (qty > 0.0 && std::isfinite(qty) &&
                    qty * entry + entryFee <= balance) {
                    position.open = true;
                    position.side = side;
                    position.qty = qty;
                    position.entry = entry;
                    position.stop = stop;
                    position.target = target;
                    position.entryTime = candle.openTimeMs;
                    position.entryFee = entryFee;
                    balance -= entryFee;
                }
            }
        }

        // Funding events are charged only while a position is open.
        while (fundingIndex < funding.rates.size() &&
               funding.rates[fundingIndex].fundingTimeMs <= candle.closeTimeMs) {
            const auto& event = funding.rates[fundingIndex++];
            if (position.open && event.fundingTimeMs >= position.entryTime) {
                const double mark = event.markPrice > 0.0 ? event.markPrice : candle.close;
                const double cashFlow = -static_cast<double>(static_cast<int>(position.side)) *
                    position.qty * mark * event.fundingRate;
                position.funding += cashFlow;
                balance += cashFlow;
            }
        }

        if (position.open) {
            const bool stopHit = position.side == TradeSide::Long
                ? candle.low <= position.stop : candle.high >= position.stop;
            const bool targetHit = position.side == TradeSide::Long
                ? candle.high >= position.target : candle.low <= position.target;
            // Conservative OHLC assumption: if both barriers trade in one bar, stop wins.
            if (stopHit) {\n                const bool gapThroughStop = position.side == TradeSide::Long\n                    ? candle.open < position.stop : candle.open > position.stop;\n                closePosition(candle, gapThroughStop ? candle.open : position.stop, "stop_loss");\n            }
            else if (targetHit) closePosition(candle, position.target, "take_profit");
        }

        double markedEquity = balance;
        if (position.open) {
            const double direction = static_cast<double>(static_cast<int>(position.side));
            markedEquity += direction * position.qty * (candle.close - position.entry);
        }
        out.equityCurve.push_back(markedEquity);
        peak = std::max(peak, markedEquity);
        if (peak > 0.0) out.maxDrawdown = std::max(out.maxDrawdown, (peak - markedEquity) / peak);
    }

    if (position.open) {
        const auto& last = series.candles.back();
        closePosition(last, last.close, "end_of_data");
        out.equityCurve.push_back(balance);
        peak = std::max(peak, balance);
        if (peak > 0.0) out.maxDrawdown = std::max(out.maxDrawdown, (peak - balance) / peak);
    }

    out.trades = out.tradeLog.size();
    double grossWins = 0.0;
    double grossLosses = 0.0;
    double winSum = 0.0;
    double lossSum = 0.0;
    for (const auto& trade : out.tradeLog) {
        if (trade.netPnl > 0.0) { ++out.wins; winSum += trade.netPnl; grossWins += trade.netPnl; }
        else if (trade.netPnl < 0.0) { ++out.losses; lossSum += -trade.netPnl; grossLosses += -trade.netPnl; }
    }
    out.finalBalance = balance;
    out.netProfit = balance - config_.initialBalance;
    out.totalReturn = out.netProfit / config_.initialBalance;
    out.winRate = out.trades ? static_cast<double>(out.wins) / out.trades : 0.0;
    out.averageWin = out.wins ? winSum / out.wins : 0.0;
    out.averageLoss = out.losses ? lossSum / out.losses : 0.0;
    out.payoffRatio = out.averageLoss > 0.0 ? out.averageWin / out.averageLoss : 0.0;
    out.profitFactor = grossLosses > 0.0 ? grossWins / grossLosses :
        (grossWins > 0.0 ? std::numeric_limits<double>::infinity() : 0.0);
    out.valid = true;
    return out;
}
}
