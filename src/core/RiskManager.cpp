#include "core/RiskManager.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <utility>

RiskManager::RiskManager(RiskConfig config, std::string stateFilePath)
    : config(config), consecutiveLosses(0), dailyPnl(0.0), halted(false),
      stateFilePath(std::move(stateFilePath)) {
    if (!std::isfinite(config.maxAbsPositionQty) || config.maxAbsPositionQty <= 0.0 ||
        !std::isfinite(config.maxOrderNotional) || config.maxOrderNotional <= 0.0 ||
        config.maxOrdersPerMinute <= 0 || config.maxConsecutiveLosses <= 0 ||
        !std::isfinite(config.maxDailyLoss) || config.maxDailyLoss <= 0.0 ||
        !std::isfinite(config.riskPerTrade) || config.riskPerTrade <= 0.0 || config.riskPerTrade > 0.02 ||
        !std::isfinite(config.maxLeverage) || config.maxLeverage <= 0.0 || config.maxLeverage > 1.0)
        throw std::invalid_argument("risk_config_limits_must_be_finite_and_positive");
    if (!this->stateFilePath.empty()) loadState();
}

void RiskManager::loadState() {
    if (!std::filesystem::exists(stateFilePath)) return;
    std::ifstream input(stateFilePath);
    if (!input.is_open()) throw std::runtime_error("cannot_read_risk_state_file");
    std::string magic;
    int losses = 0;
    int haltedValue = 0;
    double pnl = 0.0;
    std::int64_t day = -1;
    if (!(input >> magic >> day >> pnl >> losses >> haltedValue) ||
        magic != "ALPHA_RISK_V1" || day < 0 || !std::isfinite(pnl) ||
        losses < 0 || losses > config.maxConsecutiveLosses || (haltedValue != 0 && haltedValue != 1))
        throw std::runtime_error("risk_state_file_corrupt_or_invalid");
    std::string extra;
    if (input >> extra) throw std::runtime_error("risk_state_file_has_trailing_data");
    currentDayKey = day;
    dailyPnl = pnl;
    consecutiveLosses = losses;
    halted = haltedValue == 1;
}

void RiskManager::saveState() const {
    if (stateFilePath.empty() || currentDayKey < 0) return;
    const std::filesystem::path target(stateFilePath);
    if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path());
    const std::string temporary = stateFilePath + ".tmp";
    {
        std::ofstream output(temporary, std::ios::trunc);
        if (!output) throw std::runtime_error("cannot_write_risk_state_temp_file");
        output << "ALPHA_RISK_V1 " << currentDayKey << " "
               << std::setprecision(17) << dailyPnl << " "
               << consecutiveLosses << " " << (halted ? 1 : 0) << "\n";
        output.flush();
        if (!output) throw std::runtime_error("cannot_flush_risk_state_temp_file");
    }
    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    if (error) {
        std::filesystem::remove(target, error);
        error.clear();
        std::filesystem::rename(temporary, target, error);
    }
    if (error) throw std::runtime_error("cannot_atomically_replace_risk_state_file");
}

void RiskManager::rollDailyWindow(std::int64_t nowEpochSec) {
    if (nowEpochSec <= 0) return;
    const std::int64_t day = nowEpochSec / 86400;
    if (currentDayKey < 0) {
        currentDayKey = day;
        saveState();
        return;
    }
    if (day != currentDayKey) {
        currentDayKey = day;
        dailyPnl = 0.0;
        consecutiveLosses = 0;
        halted = false;
        orderTimes.clear();
        saveState();
    }
}

void RiskManager::pruneOrderWindow(std::int64_t nowEpochSec) {
    while (!orderTimes.empty() && nowEpochSec - orderTimes.front() >= 60)
        orderTimes.pop_front();
}

RiskDecision RiskManager::evaluateSized(const Signal& signal, double currentPrice,
                                        double currentPositionQty, double equity,
                                        std::int64_t nowEpochSec) {
    rollDailyWindow(nowEpochSec);
    if (!std::isfinite(equity) || equity <= 0.0 || !std::isfinite(currentPrice) ||
        currentPrice <= 0.0 || !std::isfinite(currentPositionQty))
        return {false, "invalid equity, price, or position", 0.0};
    if (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL)
        return {false, "hold signal", 0.0};
    if (!std::isfinite(signal.stopPrice) || signal.stopPrice <= 0.0 ||
        (signal.action == SignalAction::BUY && signal.stopPrice >= currentPrice) ||
        (signal.action == SignalAction::SELL && signal.stopPrice <= currentPrice))
        return {false, "invalid stop price or stop on wrong side of entry", 0.0};

    const double stopDistance = std::abs(currentPrice - signal.stopPrice);
    const double riskQuantity = (equity * config.riskPerTrade) / stopDistance;
    const double notionalCap = std::min(config.maxOrderNotional, equity * config.maxLeverage);
    const double positionQtyCap = std::min(config.maxAbsPositionQty, notionalCap / currentPrice);
    const double direction = signal.action == SignalAction::BUY ? 1.0 : -1.0;
    const bool increasingExposure = currentPositionQty == 0.0 || currentPositionQty * direction > 0.0;
    const double remainingQty = increasingExposure
        ? std::max(0.0, positionQtyCap - std::abs(currentPositionQty))
        : std::abs(currentPositionQty) + positionQtyCap;
    const double quantity = std::min(riskQuantity, remainingQty);
    if (!std::isfinite(quantity) || quantity <= 0.0)
        return {false, "risk sizing produced zero quantity under 1x equity cap", 0.0};

    Signal sized = signal;
    sized.qty = quantity;
    const auto decision = evaluate(sized, currentPrice, currentPositionQty, nowEpochSec);
    if (!decision.approved) return {false, decision.reason, 0.0};
    return {true, "approved; risk_sized_at_1pct_equity_and_1x_max_leverage", quantity};
}

RiskDecision RiskManager::evaluate(const Signal& signal, double currentPrice,
                                   double currentPositionQty, std::int64_t nowEpochSec) {
    rollDailyWindow(nowEpochSec);
    if (halted) return {false, "circuit breaker active", 0.0};
    if (signal.action == SignalAction::HOLD) return {false, "hold signal", 0.0};
    if (signal.symbol.empty() ||
        (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL) ||
        !std::isfinite(signal.qty) || !std::isfinite(currentPrice) ||
        !std::isfinite(currentPositionQty) || signal.qty <= 0.0 || currentPrice <= 0.0)
        return {false, "invalid symbol, side, quantity, price, or position", 0.0};

    pruneOrderWindow(nowEpochSec);
    if (static_cast<int>(orderTimes.size()) >= config.maxOrdersPerMinute)
        return {false, "order rate limit exceeded", 0.0};

    const double side = signal.action == SignalAction::BUY ? 1.0 : -1.0;
    const double projected = currentPositionQty + side * signal.qty;
    if (std::abs(projected) > config.maxAbsPositionQty)
        return {false, "position limit exceeded", 0.0};
    if (signal.qty * currentPrice > config.maxOrderNotional)
        return {false, "order notional limit exceeded", 0.0};

    orderTimes.push_back(nowEpochSec);
    return {true, "approved", signal.qty};
}

void RiskManager::recordTradePnl(double realizedPnl) {
    if (!std::isfinite(realizedPnl)) {
        halted = true;
        saveState();
        return;
    }
    dailyPnl += realizedPnl;
    if (realizedPnl < 0.0) ++consecutiveLosses;
    else consecutiveLosses = 0;
    if (consecutiveLosses >= config.maxConsecutiveLosses || dailyPnl <= -config.maxDailyLoss)
        halted = true;
    saveState();
}
void RiskManager::recordCashflowPnl(double cashflowPnl) {
    if (!std::isfinite(cashflowPnl)) {
        halted = true;
        saveState();
        return;
    }
    dailyPnl += cashflowPnl;
    if (dailyPnl <= -config.maxDailyLoss) halted = true;
    saveState();
}

void RiskManager::beginDailyReplay(std::int64_t nowEpochSec) {
    if (nowEpochSec <= 0) throw std::invalid_argument("daily_replay_requires_positive_epoch");
    currentDayKey = nowEpochSec / 86400;
    dailyPnl = 0.0;
    consecutiveLosses = 0;
    halted = false;
    orderTimes.clear();
    saveState();
}

void RiskManager::resetDaily() {
    dailyPnl = 0.0;
    consecutiveLosses = 0;
    halted = false;
    orderTimes.clear();
    saveState();
}
bool RiskManager::isHalted() const { return halted; }
