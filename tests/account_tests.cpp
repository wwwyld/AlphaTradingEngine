#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "account/FillEvent.h"
#include "account/FundingRate.h"
#include "research/NetRiskReward.h"
#include "execution/PaperBroker.h"
#include "execution/PaperAccountStateStore.h"
#include "execution/PaperTradingSession.h"
#include "core/PositionSizer.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace {

bool closeTo(double a, double b) {
    return std::abs(a - b) < 1e-9;
}

int testPaperBrokerFeesSlippageAndOneXCap() {
    const std::string statePath = "test_paper_broker_state.csv";
    account::AccountManager manager(100.0);
    Execution engine(statePath);
    execution::PaperExecutionConfig config;
    config.takerFeeRate = 0.0005;
    config.slippageBps = 2.0;

    Signal buy{"BTCUSDT", SignalAction::BUY, 1.0, 0.001, "paper test"};
    const auto result = execution::PaperBroker{}.execute(engine, manager, buy, 65000.0, "t1", config);
    if (!result.approved) return 1;
    if (std::fabs(result.fillPrice - 65013.0) > 1e-9) return 2;
    if (std::fabs(result.fee - 0.0325065) > 1e-9) return 3;
    if (std::fabs(manager.account().equity - (100.0 - result.fee)) > 1e-8) return 4;
    if (std::fabs(manager.account().margin - result.fillPrice * 0.001) > 1e-8) return 5;
    if (std::fabs(manager.pnl().totalFees - result.fee) > 1e-9) return 6;
    if (std::fabs(manager.pnl().totalPnL() + result.fee) > 1e-8) return 7;

    const auto rejected = execution::PaperBroker{}.execute(engine, manager, buy, 65000.0, "t2", config);
    if (rejected.approved || rejected.reason != "paper order exceeds available 1x equity") return 8;

    Signal invalid = buy;
    invalid.qty = 0.0;
    const auto invalidResult = execution::PaperBroker{}.execute(
        engine, manager, invalid, 65000.0, "invalid", config);
    if (invalidResult.approved || invalidResult.reason != "invalid paper order or execution configuration") return 9;

    // An unresolved order blocks any subsequent paper order to prevent duplicate exposure.
    Execution pendingEngine("test_paper_pending_state.csv");
    pendingEngine.submitOrder(buy, "pending", "paper-test");
    const auto blocked = execution::PaperBroker{}.execute(
        pendingEngine, manager, buy, 65000.0, "blocked", config);
    if (blocked.approved || blocked.reason != "paper execution has an unresolved open order") return 10;
    if (pendingEngine.openOrders().size() != 1) return 11;
    return 0;
}

int testPaperShortOpenAndCoverRoundTrip() {
    account::AccountManager manager(100.0);
    Execution engine("test_paper_short_state.csv");
    execution::PaperExecutionConfig config;
    config.takerFeeRate = 0.0005;
    config.slippageBps = 2.0;

    Signal openShort{"BTCUSDT", SignalAction::SELL, 1.0, 0.001, "short open"};
    const auto opened = execution::PaperBroker{}.execute(
        engine, manager, openShort, 65000.0, "short-open", config);
    if (!opened.approved) return 1;
    if (opened.fillPrice >= 65000.0) return 2;
    const auto* shortPosition = manager.positions().get("BTCUSDT");
    if (!shortPosition || !closeTo(shortPosition->quantity, -0.001)) return 3;

    Signal cover{"BTCUSDT", SignalAction::BUY, 1.0, 0.001, "short cover"};
    const auto closed = execution::PaperBroker{}.execute(
        engine, manager, cover, 64000.0, "short-cover", config);
    if (!closed.approved) return 4;
    const auto* flatPosition = manager.positions().get("BTCUSDT");
    if (flatPosition && !closeTo(flatPosition->quantity, 0.0)) return 5;
    if (manager.pnl().realizedPnL <= 0.0) return 6;
    if (manager.pnl().totalFees <= opened.fee) return 7;
    if (!closeTo(manager.pnl().unrealizedPnL, 0.0)) return 8;
    if (!closeTo(manager.account().equity,
        100.0 + manager.pnl().realizedPnL - manager.pnl().totalFees)) return 9;
    return 0;
}

int testAccountFlow() {
    account::AccountManager manager(10000.0);

    account::FillEvent buy;
    buy.symbol = "BTCUSDT";
    buy.quantity = 1.0;
    buy.price = 5000.0;
    buy.isBuy = true;
    manager.onFill(buy);

    const auto* position = manager.positions().get("BTCUSDT");
    if (!position || !closeTo(position->quantity, 1.0) || !closeTo(position->averagePrice, 5000.0)) return 1;
    if (!closeTo(manager.account().cash, 5000.0)) return 2;

    manager.markToMarket("BTCUSDT", 5500.0);
    if (!closeTo(manager.pnl().unrealizedPnL, 500.0)) return 3;
    if (!closeTo(manager.account().equity, 10500.0)) return 4;

    return 0;
}

int testPartialCloseAndPositionReversalPnL() {
    account::AccountManager manager(10000.0);
    account::FillEvent buy;
    buy.symbol = "BTCUSDT";
    buy.quantity = 1.0;
    buy.price = 5000.0;
    buy.isBuy = true;
    manager.onFill(buy);

    account::FillEvent partialClose;
    partialClose.symbol = "BTCUSDT";
    partialClose.quantity = 0.4;
    partialClose.price = 5500.0;
    partialClose.isBuy = false;
    manager.onFill(partialClose);

    if (!closeTo(manager.pnl().realizedPnL, 200.0)) return 1;
    const auto* afterPartial = manager.positions().get("BTCUSDT");
    if (!afterPartial || !closeTo(afterPartial->quantity, 0.6)) return 2;
    if (!closeTo(afterPartial->averagePrice, 5000.0)) return 3;

    account::FillEvent reverse;
    reverse.symbol = "BTCUSDT";
    reverse.quantity = 1.0;
    reverse.price = 5500.0;
    reverse.isBuy = false;
    manager.onFill(reverse);

    if (!closeTo(manager.pnl().realizedPnL, 500.0)) return 4;
    const auto* afterReverse = manager.positions().get("BTCUSDT");
    if (!afterReverse || !closeTo(afterReverse->quantity, -0.4)) return 5;
    if (!closeTo(afterReverse->averagePrice, 5500.0)) return 6;
    return 0;
}

int testTradeEventBridge() {
    account::AccountManager manager(10000.0);
    EventBus bus;
    account::AccountEventHandler handler(bus, manager);

    Event event;
    event.type = EventType::TRADE;
    event.symbol = "ETHUSDT";
    event.action = "BUY";
    event.price = 2000.0;
    event.qty = 2.0;
    bus.publish(event);

    const auto* position = manager.positions().get("ETHUSDT");
    if (!position || !closeTo(position->quantity, 2.0)) return 1;
    if (!closeTo(manager.account().cash, 6000.0)) return 2;
    return 0;
}

int testPaperAccountStartsAt100AndParsesExecutionSide() {
    account::AccountManager manager(100.0);
    EventBus bus;
    account::AccountEventHandler handler(bus, manager);

    Event trade;
    trade.type = EventType::TRADE;
    trade.symbol = "BTCUSDT";
    trade.action = "BUY|id=7";
    trade.price = 65000.0;
    trade.qty = 0.001;
    bus.publish(trade);

    const auto* position = manager.positions().get("BTCUSDT");
    if (!position || !closeTo(position->quantity, 0.001)) return 1;
    if (!closeTo(manager.account().cash, 35.0)) return 2;
    if (!closeTo(manager.account().equity, 100.0)) return 3;
    if (!closeTo(manager.account().margin, 65.0)) return 4;
    if (!closeTo(manager.account().available, 35.0)) return 5;
    return 0;
}

int testAlreadyAppliedPaperTradeIsNotBookedTwice() {
    account::AccountManager manager(100.0);
    EventBus bus;
    account::AccountEventHandler handler(bus, manager);

    account::FillEvent fill;
    fill.symbol = "BTCUSDT";
    fill.quantity = 0.001;
    fill.price = 65000.0;
    fill.isBuy = true;
    fill.fee = 0.0325;
    manager.onFill(fill);

    Event telemetry;
    telemetry.type = EventType::TRADE;
    telemetry.symbol = "BTCUSDT";
    telemetry.action = "PAPER_ENTRY";
    telemetry.price = 65000.0;
    telemetry.qty = 0.001;
    telemetry.fee = 0.0325;
    telemetry.accountApplied = true;
    bus.publish(telemetry);

    const auto* position = manager.positions().get("BTCUSDT");
    if (!position || !closeTo(position->quantity, 0.001)) return 1;
    if (!closeTo(manager.account().cash, 34.9675)) return 2;
    if (!closeTo(manager.pnl().totalFees, 0.0325)) return 3;
    return 0;
}

int testAccountLedgerRestore() {
    account::AccountManager manager(100.0);
    account::Account restored;
    restored.cash = 80.0;
    restored.equity = 81.0;
    restored.margin = 65.0;
    restored.available = 16.0;
    account::Position position;
    position.symbol = "BTCUSDT";
    position.quantity = 0.001;
    position.averagePrice = 65000.0;
    position.unrealizedPnL = 1.0;
    if (!manager.restoreState(restored, position, 2.0, 1.0, 0.5)) return 1;
    const auto* loaded = manager.positions().get("BTCUSDT");
    if (!loaded || !closeTo(loaded->quantity, 0.001) || !closeTo(loaded->averagePrice, 65000.0)) return 2;
    if (!closeTo(manager.account().cash, 80.0) || !closeTo(manager.account().equity, 81.0)) return 3;
    if (!closeTo(manager.pnl().realizedPnL, 2.0) ||
        !closeTo(manager.pnl().unrealizedPnL, 1.0) ||
        !closeTo(manager.pnl().totalFees, 0.5)) return 4;
    account::Position invalid = position;
    invalid.symbol = "ETHUSDT";
    if (manager.restoreState(restored, invalid, 2.0, 1.0, 0.5)) return 5;
    return 0;
}

int testPaperSessionProtectionRestore() {
    account::AccountManager manager(100.0);
    Execution engine("test_paper_session_restore_state.csv");
    execution::PaperTradingSession session(manager, engine);
    execution::PaperSessionCheckpointState protectedState;
    protectedState.protectionActive = true;
    protectedState.stopPrice = 64000.0;
    protectedState.targetPrice = 67000.0;
    protectedState.lastEntrySignalTime = 123456;
    if (!session.restoreCheckpointState(protectedState, 0.001)) return 1;
    const auto roundTrip = session.checkpointState();
    if (!roundTrip.protectionActive || !closeTo(roundTrip.stopPrice, 64000.0) ||
        !closeTo(roundTrip.targetPrice, 67000.0) ||
        roundTrip.lastEntrySignalTime != 123456) return 2;
    if (session.restoreCheckpointState({}, 0.001)) return 3;
    return 0;
}

int testOnePercentRiskAndOneXLeverage() {
    risk::PositionSizingConfig config;
    config.quantityStep = 0.0001;
    config.minQuantity = 0.0001;
    const auto sized = risk::calculatePositionSize(100.0, 65000.0, 64000.0, true, config);
    if (!sized.approved) return 1;
    if (!closeTo(sized.riskBudget, 1.0)) return 2;
    if (!closeTo(sized.quantity, 0.0009)) return 3;
    if (sized.estimatedTotalLoss > sized.riskBudget + 1e-9) return 4;
    if (sized.estimatedCosts <= 0.0) return 10;
    if (sized.leverage > 1.0 + 1e-9) return 5;

    const auto leverageCapped = risk::calculatePositionSize(200.0, 65000.0, 64900.0, true, config);
    if (!leverageCapped.approved) return 6;
    if (leverageCapped.leverage > 1.0 + 1e-9) return 7;
    if (leverageCapped.leverage < 0.95) return 8;
    if (leverageCapped.estimatedTotalLoss > leverageCapped.riskBudget + 1e-9) return 9;

    const auto shortSized = risk::calculatePositionSize(100.0, 65000.0, 66000.0, false, config);
    if (!shortSized.approved) return 11;
    if (shortSized.estimatedTotalLoss > shortSized.riskBudget + 1e-9) return 12;
    if (shortSized.leverage > 1.0 + 1e-9) return 13;
    return 0;
}

int testPositionSizerRejectsInvalidStopsAndInputs() {
    risk::PositionSizingConfig config;
    config.quantityStep = 0.001;
    config.minQuantity = 0.001;
    if (risk::calculatePositionSize(100.0, 65000.0, 65100.0, true, config).approved) return 1;
    if (risk::calculatePositionSize(100.0, 65000.0, 64900.0, false, config).approved) return 2;
    if (risk::calculatePositionSize(0.0, 65000.0, 64000.0, true, config).approved) return 3;
    if (risk::calculatePositionSize(100.0, 65000.0, 64000.0, true).approved) return 4;
    risk::PositionSizingConfig coarse = config;
    coarse.quantityStep = 0.01;
    if (risk::calculatePositionSize(100.0, 65000.0, 64999.0, true, coarse).approved) return 5;
    return 0;
}


int testFundingSettlementDirectionAndIdempotency() {
    account::FundingSettlementGuard longGuard;
    const auto longPayment = longGuard.settle(0.01, 50000.0, 0.01, 1000);
    if (!longPayment.applied || !closeTo(longPayment.cashDelta, -5.0)) return 1;
    if (!closeTo(longGuard.totalFundingPaid(), -5.0)) return 2;

    const auto duplicate = longGuard.settle(0.01, 50000.0, 0.01, 1000);
    if (duplicate.applied || duplicate.reason != std::string("funding event already processed or out of order")) return 3;
    const auto older = longGuard.settle(0.01, 50000.0, 0.01, 900);
    if (older.applied) return 4;

    account::FundingSettlementGuard shortGuard;
    const auto shortReceipt = shortGuard.settle(-0.01, 50000.0, 0.01, 1000);
    if (!shortReceipt.applied || !closeTo(shortReceipt.cashDelta, 5.0)) return 5;

    account::FundingSettlementGuard negativeRateGuard;
    const auto negativeRateReceipt = negativeRateGuard.settle(0.01, 50000.0, -0.002, 1000);
    if (!negativeRateReceipt.applied || !closeTo(negativeRateReceipt.cashDelta, 1.0)) return 6;

    account::FundingSettlementGuard restored;
    if (!restored.restore(longGuard.lastProcessedFundingTimeMs(), longGuard.totalFundingPaid())) return 7;
    const auto replayAfterRestore = restored.settle(0.01, 50000.0, 0.01, 1000);
    if (replayAfterRestore.applied) return 8;

    account::FundingSettlementGuard flatGuard;
    const auto flatEvent = flatGuard.settle(0.0, 50000.0, 0.01, 1000);
    if (!flatEvent.applied || !closeTo(flatEvent.cashDelta, 0.0) ||
        flatGuard.lastProcessedFundingTimeMs() != 1000) return 9;
    if (flatGuard.settle(0.01, 0.0, 0.01, 1000).applied) return 10;
    return 0;
}


int testNetRiskRewardIncludesTradingCosts() {
    research::NetRiskRewardInput input;
    input.quantity = 0.01;
    input.entryPrice = 50000.0;
    input.stopPrice = 49000.0;
    input.targetPrice = 52500.0;
    input.takerFeeRate = 0.0005;
    input.slippageBps = 2.0;
    input.expectedFundingCashDelta = -2.0;
    input.isLong = true;
    const auto longResult = research::calculateNetRiskReward(input);
    if (!longResult.valid || longResult.netRR <= 0.0) return 1;
    if (!(longResult.netReward < longResult.grossReward)) return 2;
    if (!(longResult.netRisk > longResult.grossRisk)) return 3;
    if (research::calculateNetRiskReward(input, longResult.netRR + 0.01).meetsMinimum) return 4;
    if (!research::calculateNetRiskReward(input, longResult.netRR - 0.01).meetsMinimum) return 5;

    input.usePathSpecificFunding = true;
    input.expectedFundingCashDeltaToTarget = -3.0;
    input.expectedFundingCashDeltaToStop = -4.0;
    const auto pathSpecific = research::calculateNetRiskReward(input);
    if (!pathSpecific.valid || !(pathSpecific.netReward < longResult.netReward) ||
        !(pathSpecific.netRisk > longResult.netRisk)) return 6;
    input.usePathSpecificFunding = false;
    input.isLong = false;
    input.entryPrice = 50000.0;
    input.stopPrice = 51000.0;
    input.targetPrice = 47500.0;
    input.expectedFundingCashDelta = 2.0;
    const auto shortResult = research::calculateNetRiskReward(input);
    if (!shortResult.valid || shortResult.netRR <= 0.0) return 6;

    input.expectedFundingCashDelta = -1e9;
    if (research::calculateNetRiskReward(input).valid) return 7;
    input.expectedFundingCashDelta = 0.0;
    input.stopPrice = 49999.0;
    if (research::calculateNetRiskReward(input).valid) return 8;
    return 0;
}


int testAccountManagerFundingSettlement() {
    account::AccountManager manager(10000.0);
    const auto first = manager.settleFunding(0.01, 50000.0, 0.0001, 1710000000000LL);
    if (!first.applied || !closeTo(first.cashDelta, -0.05) ||
        !closeTo(manager.account().cash, 9999.95) ||
        !closeTo(manager.totalFundingCashImpact(), -0.05) ||
        manager.lastProcessedFundingTimeMs() != 1710000000000LL) return 1;
    const auto duplicate = manager.settleFunding(0.01, 50000.0, 0.0001, 1710000000000LL);
    if (duplicate.applied || !closeTo(manager.account().cash, 9999.95)) return 2;
    const auto stale = manager.settleFunding(0.01, 50000.0, 0.0001, 1709999999999LL);
    if (stale.applied) return 3;

    account::Account restoredAccount = manager.account();
    account::Position flatPosition;
    account::AccountManager restored(1.0);
    if (!restored.restoreState(restoredAccount, flatPosition, 0.0, 0.0, 0.0,
                               manager.totalFundingCashImpact(), manager.lastProcessedFundingTimeMs())) return 4;
    if (restored.settleFunding(0.01, 50000.0, 0.0001, 1710000000000LL).applied) return 5;
    if (!closeTo(restored.account().cash, 9999.95)) return 6;

    account::AccountManager shortManager(10000.0);
    const auto shortFunding = shortManager.settleFunding(-0.01, 50000.0, 0.0001, 1710000000000LL);
    if (!shortFunding.applied || !closeTo(shortFunding.cashDelta, 0.05) ||
        !closeTo(shortManager.account().cash, 10000.05)) return 7;
    return 0;
}

int testFundingCashBooking() {
    account::AccountManager manager(10000.0);
    const auto debit = manager.settleFunding(0.01, 50000.0, 0.01, 1000);
    if (!debit.applied || !closeTo(debit.cashDelta, -5.0)) return 1;
    if (!closeTo(manager.account().cash, 9995.0) ||
        !closeTo(manager.account().equity, 9995.0) ||
        !closeTo(manager.account().available, 9995.0) ||
        !closeTo(manager.totalFundingCashImpact(), -5.0)) return 2;
    const auto credit = manager.settleFunding(-0.01, 50000.0, 0.004, 2000);
    if (!credit.applied || !closeTo(credit.cashDelta, 2.0)) return 3;
    if (!closeTo(manager.account().cash, 9997.0) ||
        !closeTo(manager.totalFundingCashImpact(), -3.0)) return 4;

    account::AccountManager insolvent(10000.0);
    const auto rejected = insolvent.settleFunding(1.0, 50000.0, 0.3, 1000);
    if (rejected.applied || insolvent.lastProcessedFundingTimeMs() != 0 ||
        !closeTo(insolvent.account().cash, 10000.0)) return 5;
    const auto invalid = insolvent.settleFunding(0.01, 50000.0,
        std::numeric_limits<double>::quiet_NaN(), 1000);
    if (invalid.applied || insolvent.lastProcessedFundingTimeMs() != 0) return 6;

    account::AccountManager flat(10000.0);
    const auto noPosition = flat.settleFunding(0.0, 50000.0, 0.01, 1000);
    if (!noPosition.applied || !closeTo(noPosition.cashDelta, 0.0) ||
        flat.lastProcessedFundingTimeMs() != 1000 || !closeTo(flat.account().cash, 10000.0)) return 7;
    return 0;
}


int testPaperRestartRestoresAccountExecutionProtectionAndFundingGuard() {
    const std::string executionPath = "test_paper_restart_execution.csv";
    const std::string checkpointPath = "test_paper_restart_checkpoint.csv";
    std::remove(executionPath.c_str());
    std::remove(checkpointPath.c_str());

    constexpr std::int64_t fundingTime = 1710000000000LL;
    constexpr double markPrice = 50100.0;
    execution::PaperAccountCheckpoint checkpoint;
    {
        account::AccountManager account(10000.0);
        Execution journal(executionPath);
        execution::PaperExecutionConfig executionConfig;
        executionConfig.takerFeeRate = 0.0005;
        executionConfig.slippageBps = 2.0;
        Signal entry{"BTCUSDT", SignalAction::BUY, 1.0, 0.01, "restart-test"};
        const auto fill = execution::PaperBroker{}.execute(
            journal, account, entry, 50000.0, "1710000000000", executionConfig);
        if (!fill.approved || !closeTo(journal.positionQty(), 0.01) ||
            !closeTo(account.positions().get("BTCUSDT")->quantity, 0.01)) return 1;

        account.markToMarket("BTCUSDT", markPrice);
        const auto settlement = account.settleFunding(0.01, markPrice, 0.0001, fundingTime);
        if (!settlement.applied || !closeTo(settlement.cashDelta, -0.0501)) return 2;

        checkpoint.initialEquity = 10000.0;
        checkpoint.cash = account.account().cash;
        checkpoint.equity = account.account().equity;
        checkpoint.margin = account.account().margin;
        checkpoint.available = account.account().available;
        const auto* position = account.positions().get("BTCUSDT");
        checkpoint.positionQty = position->quantity;
        checkpoint.averagePrice = position->averagePrice;
        checkpoint.realizedPnL = account.pnl().realizedPnL;
        checkpoint.unrealizedPnL = account.pnl().unrealizedPnL;
        checkpoint.totalFees = account.pnl().totalFees;
        checkpoint.totalFundingCashImpact = account.totalFundingCashImpact();
        checkpoint.lastProcessedFundingTimeMs = account.lastProcessedFundingTimeMs();
        checkpoint.protectionActive = true;
        checkpoint.stopPrice = 49000.0;
        checkpoint.targetPrice = 52500.0;
        checkpoint.lastEntrySignalTime = fundingTime;
        checkpoint.lastMarkTime = fundingTime + 1000;
        checkpoint.lastMarkPrice = markPrice;

        execution::PaperAccountStateStore store(checkpointPath);
        std::string error;
        if (!store.save(checkpoint, error)) return 3;
    }

    {
        execution::PaperAccountStateStore store(checkpointPath);
        execution::PaperAccountCheckpoint restored;
        std::string error;
        if (!store.load(restored, error)) return 4;

        Execution restoredJournal(executionPath);
        if (!restoredJournal.openOrders().empty() ||
            !closeTo(restoredJournal.positionQty(), restored.positionQty) ||
            !closeTo(restoredJournal.avgEntryPrice(), restored.averagePrice)) return 5;

        account::AccountManager restoredAccountManager(10000.0);
        account::Account restoredAccount;
        restoredAccount.cash = restored.cash;
        restoredAccount.equity = restored.equity;
        restoredAccount.margin = restored.margin;
        restoredAccount.available = restored.available;
        account::Position restoredPosition;
        restoredPosition.symbol = restored.symbol;
        restoredPosition.quantity = restored.positionQty;
        restoredPosition.averagePrice = restored.averagePrice;
        restoredPosition.unrealizedPnL = restored.unrealizedPnL;
        if (!restoredAccountManager.restoreState(
                restoredAccount, restoredPosition, restored.realizedPnL,
                restored.unrealizedPnL, restored.totalFees,
                restored.totalFundingCashImpact, restored.lastProcessedFundingTimeMs)) return 6;

        const auto duplicate = restoredAccountManager.settleFunding(
            restored.positionQty, restored.lastMarkPrice, 0.0001, fundingTime);
        if (duplicate.applied ||
            !closeTo(restoredAccountManager.account().cash, restored.cash) ||
            restoredAccountManager.lastProcessedFundingTimeMs() != fundingTime) return 7;

        execution::PaperTradingSession session(restoredAccountManager, restoredJournal);
        execution::PaperSessionCheckpointState sessionState{
            restored.protectionActive, restored.stopPrice, restored.targetPrice,
            restored.lastEntrySignalTime};
        if (!session.restoreCheckpointState(sessionState, restored.positionQty)) return 8;
        const auto roundTrip = session.checkpointState();
        if (!roundTrip.protectionActive ||
            !closeTo(roundTrip.stopPrice, restored.stopPrice) ||
            !closeTo(roundTrip.targetPrice, restored.targetPrice) ||
            roundTrip.lastEntrySignalTime != restored.lastEntrySignalTime) return 9;
    }

    std::remove(executionPath.c_str());
    std::remove(checkpointPath.c_str());
    return 0;
}

}

int main() {
    const int paperBrokerResult = testPaperBrokerFeesSlippageAndOneXCap();
    if (paperBrokerResult != 0) {
        std::cerr << "paper broker fee/slippage test failed: " << paperBrokerResult << '\n';
        return 50 + paperBrokerResult;
    }

    const int shortRoundTripResult = testPaperShortOpenAndCoverRoundTrip();
    if (shortRoundTripResult != 0) {
        std::cerr << "paper short round-trip test failed: " << shortRoundTripResult << '\n';
        return 60 + shortRoundTripResult;
    }

    const int accountResult = testAccountFlow();
    if (accountResult != 0) {
        std::cerr << "account flow test failed: " << accountResult << '\n';
        return accountResult;
    }

    const int pnlResult = testPartialCloseAndPositionReversalPnL();
    if (pnlResult != 0) {
        std::cerr << "partial close/reversal PnL test failed: " << pnlResult << '\n';
        return 40 + pnlResult;
    }

    const int bridgeResult = testTradeEventBridge();
    if (bridgeResult != 0) {
        std::cerr << "trade event bridge test failed: " << bridgeResult << '\n';
        return bridgeResult;
    }

    const int paperAccountResult = testPaperAccountStartsAt100AndParsesExecutionSide();
    if (paperAccountResult != 0) {
        std::cerr << "paper account bridge test failed: " << paperAccountResult << '\n';
        return 30 + paperAccountResult;
    }

    const int alreadyAppliedResult = testAlreadyAppliedPaperTradeIsNotBookedTwice();
    if (alreadyAppliedResult != 0) {
        std::cerr << "already-applied paper trade test failed: " << alreadyAppliedResult << '\n';
        return 70 + alreadyAppliedResult;
    }

    const int restoreResult = testAccountLedgerRestore();
    if (restoreResult != 0) {
        std::cerr << "account ledger restore test failed: " << restoreResult << '\n';
        return 80 + restoreResult;
    }
    const int sessionRestoreResult = testPaperSessionProtectionRestore();
    if (sessionRestoreResult != 0) {
        std::cerr << "paper session restore test failed: " << sessionRestoreResult << '\n';
        return 90 + sessionRestoreResult;
    }

    const int restartResult = testPaperRestartRestoresAccountExecutionProtectionAndFundingGuard();
    if (restartResult != 0) {
        std::cerr << "paper restart recovery test failed: " << restartResult << '\n';
        return 130 + restartResult;
    }

    const int fundingCashResult = testFundingCashBooking();
    if (fundingCashResult != 0) {
        std::cerr << "funding cash booking test failed: " << fundingCashResult << '\n';
        return 120 + fundingCashResult;
    }

    const int netRrResult = testNetRiskRewardIncludesTradingCosts();
    if (netRrResult != 0) {
        std::cerr << "net RR cost model test failed: " << netRrResult << '\n';
        return 110 + netRrResult;
    }

    const int fundingResult = testFundingSettlementDirectionAndIdempotency();
    if (fundingResult != 0) {
        std::cerr << "funding settlement test failed: " << fundingResult << '\n';
        return 100 + fundingResult;
    }

    const int sizingResult = testOnePercentRiskAndOneXLeverage();
    if (sizingResult != 0) {
        std::cerr << "position sizing test failed: " << sizingResult << '\n';
        return 10 + sizingResult;
    }

    const int invalidInputResult = testPositionSizerRejectsInvalidStopsAndInputs();
    if (invalidInputResult != 0) {
        std::cerr << "position sizing validation test failed: " << invalidInputResult << '\n';
        return 20 + invalidInputResult;
    }

    std::cout << "account and position sizing tests passed\n";
    return 0;
}
