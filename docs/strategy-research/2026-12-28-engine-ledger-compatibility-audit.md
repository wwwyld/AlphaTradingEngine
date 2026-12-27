# 2026-12-28 — AlphaTradingEngine account ledger compatibility audit

## Scope

Inspect the current `main` branch account and execution code to determine whether its existing PAPER account can serve as the common accounting foundation for grid strategy backtests.

This is a source audit and contract design only. No source code was modified, compiled, or executed in this review. All findings are pinned to the main-branch base commit observed during retrieval: `44c5798bfcf4ccce3ffd2abb8070453e1eb994b9`.

## Files inspected

- `README.md`
- `CMakeLists.txt`
- `config/risk.conf`
- `include/account/Account.h`
- `include/account/AccountManager.h`
- `include/account/FillEvent.h`
- `include/account/PnLEngine.h`
- `include/account/Position.h`
- `include/account/PositionManager.h`
- `include/account/AccountEventHandler.h`
- `include/execution/PaperBroker.h`
- `include/execution/PaperAccountStateStore.h`
- `include/core/Execution.h`
- `src/core/Execution.cpp`
- `include/core/PositionSizer.h`
- `tests/account_tests.cpp`

## Finding 1 — Research backtest capital and PAPER starting capital are two different profiles

The research ledger's standard experiment contract uses 10,000 USDT. Current main README says the PAPER account starts with 100 USDT. `PaperAccountCheckpoint` also defaults cash/equity/available to 100, and tests explicitly assert the 100-USDT PAPER profile. Other account unit tests construct 10,000-USDT accounts for arithmetic checks.

This is not necessarily a defect: the PAPER runtime and offline strategy research may use different starting capital. It becomes a defect if a backtest silently inherits the PAPER default or if strategy competitors use different capital.

Required explicit profiles:
- `ResearchBacktestConfig.initialEquity = 10000.0` (fixed for all head-to-head competitors).
- `PaperRuntimeConfig.initialEquity = 100.0` (runtime default; configurable only through explicit configuration).
- Every report must print profile name, starting equity, and config hash.
- The two defaults must never be shared implicitly.

## Finding 2 — Current account cash field is not a conventional futures wallet balance

`AccountManager::onFill` applies the full trade notional to `account_.cash`: buys subtract quantity × price; sells add it. `markToMarket` then calculates equity as cash plus signed position quantity × mark price, and margin as absolute marked notional.

For a linear perpetual, the equity arithmetic can reconcile to gross P&L minus fees under this synthetic offset convention. However, the field named `cash` is not the exchange-style wallet balance: opening a long subtracts the entire notional, while opening a short adds it. It is effectively a counter-account offsetting signed marked position value.

Do not extend this field with funding or maintenance-margin logic while assuming it is wallet balance. The backtest ledger should use explicit fields:
- walletBalance: initial wallet + realized P&L - fees + funding cash flows.
- unrealizedPnL: signed quantity × (mark - average entry) for linear USDT contracts.
- equity: walletBalance + unrealizedPnL.
- initialMargin: gross notional / configured leverage.
- maintenanceMargin: exchange-tier function of gross notional.
- availableBalance: equity - initialMargin (or the exact exchange-specific available-margin definition).
- liquidationEquity: equity less modeled closing fees, spread, slippage, and other immediate close costs.

Preserve the existing PAPER account until its semantics are deliberately migrated. Do not silently reinterpret the persisted checkpoint's `cash` field.

## Finding 3 — Fill events do not preserve a durable fill identity

`FillEvent` has `orderId`, `symbol`, quantity, price, side, timestamp, and fee. But `toFillEvent(const Event&)` copies symbol, quantity, price, fee, and side only. It does not populate orderId or timestamp. The order identifier is embedded in a free-form action string such as `BUY|id=123`.

`AccountManager::onFill` has no internal deduplication guard. `AccountEventHandler` skips an event when `accountApplied` is true, but this is a boolean event flag rather than a persistent per-fill identity ledger.

For a deterministic research ledger, every fill must carry a stable unique `fillId` and `orderId` as structured fields. The account must reject a fill whose `fillId` has already been booked. Replaying the same event twice must not change wallet balance, quantity, realized P&L, fees, funding, or equity on the second application.

This matters especially for partial fills: one order may produce multiple distinct fill IDs, while duplicate delivery of an individual fill must be idempotent.

## Finding 4 — Existing position/PnL arithmetic is a useful starting point, not a complete perpetual ledger

The inspected implementation:
- Tracks signed position quantity and average entry price.
- Calculates gross realized P&L when fills reduce or reverse a position.
- Calculates unrealized P&L from mark price.
- Accumulates total fees.
- Has tests for partial close, reversal, long/short round trip, and a 1x notional check in PAPER.

Gaps for research-grade use:
- No funding cash-flow ledger or funding timestamps.
- No maintenance-margin tiers or liquidation simulation.
- No explicit maker/taker classification in `FillEvent`.
- No spread / market-impact model in the account ledger itself.
- No explicit liquidation-equity calculation.
- No durable fill ID deduplication in AccountManager.
- Current PAPER Broker models slippage and taker fees, but does not model exchange order-book queue position or partial fills.

The existing tests demonstrate selected arithmetic paths; they do not establish a complete futures account simulation.

## Finding 5 — The 1x PAPER exposure check is not a replacement for a full risk ledger

`PaperBroker` checks post-order absolute notional against equity after the estimated fee. This is a useful guard for its simple PAPER execution model. It does not model funding, maintenance margin, adverse stop gaps, forced liquidation, or stressed liquidation costs.

The position sizer explicitly states that funding, stop gaps, and extreme liquidity events are outside its estimate. Therefore a 1x notional cap and 1% stop-risk budget are separate controls:
- 1x cap constrains gross notional.
- 1% risk budget constrains estimated loss to the chosen stop under the assumed execution/cost model.
- Neither guarantees a realized loss cannot exceed 1% after a gap, outage, liquidation, or severe slippage.

## Common grid ledger contract

### Canonical account state

Use a single BTCUSDT linear-perpetual position initially:
- walletBalance
- equity
- availableBalance
- initialMargin
- maintenanceMargin
- signedPositionQty
- averageEntryPrice
- realizedTradingPnL
- unrealizedPnL
- totalTradingFees
- cumulativeFunding
- cumulativeSlippage
- cumulativeSpreadCost
- grossNotional
- liquidationPrice / liquidationState (from the selected exchange margin model)

### Canonical fill event

Every fill record must include:
- fillId (globally unique within the run)
- orderId
- timestamp (exchange/event time)
- symbol
- side
- quantity
- fillPrice
- makerOrTaker
- feeRate and feeAmount
- executionReason (grid level, reset, stop, reduce-only, forced close, liquidation)
- referencePrice and modeled slippage/spread attribution

### Event application invariants

1. A fill ID is applied at most once.
2. Quantity and price are positive finite values; fee is non-negative finite.
3. Position quantity changes exactly by signed fill quantity.
4. Realized P&L applies only to the closed portion.
5. Entry price for any residual reversed position becomes the reversal fill price.
6. Fees are charged exactly once per fill.
7. Funding is applied exactly once per funding timestamp to the position existing at that timestamp.
8. Equity = walletBalance + unrealizedPnL.
9. Available balance and margin are recomputed from the same mark and exchange margin schedule.
10. Grid reset changes strategy levels/state only; it cannot create/delete account equity or position quantity.

## Hand-checkable deterministic test vectors

All examples are arithmetic fixtures, not claims about a live exchange's exact margin tier. Assume linear USDT BTCUSDT, no funding unless specified, and fee charged on fill notional.

### Case A — Long open, mark up, close

Initial wallet = 10,000 USDT. Buy 0.01 BTC at 60,000; taker fee 5 bps = 0.30 USDT. Mark at 61,000.

Expected:
- walletBalance after entry = 9,999.70
- unrealizedPnL = +10.00
- equity = 10,009.70
- gross notional at mark = 610.00
- at 1x, initial margin = 610.00
- available before maintenance reserve = 9,399.70

Close 0.01 BTC at 60,900; exit fee = 0.3045 USDT.
- gross realized trading P&L = +9.00
- total fees = 0.6045
- final wallet/equity = 10,008.3955
- final position = 0

### Case B — Short open, mark down, close

Initial wallet = 10,000 USDT. Sell 0.01 BTC at 60,000; entry fee = 0.30. Mark at 59,000.

Expected:
- walletBalance = 9,999.70 (opening a futures short does not credit the full notional to wallet balance)
- unrealizedPnL = +10.00
- equity = 10,009.70
- gross notional = 590.00
- initial margin at 1x = 590.00

Buy to close 0.01 BTC at 59,100; exit fee = 0.2955.
- gross realized trading P&L = +9.00
- total fees = 0.5955
- final equity = 10,008.4045
- final position = 0

### Case C — Partial close

Buy 0.02 BTC at 60,000. Sell 0.005 BTC at 61,000.
- realized gross P&L = +5.00
- remaining position = +0.015 BTC
- remaining average entry = 60,000
- remaining unrealized P&L at 61,000 = +15.00

### Case D — Reversal

Buy 0.01 BTC at 60,000. Sell 0.015 BTC at 59,000.
- realized gross P&L on closed 0.01 = -10.00
- remaining position = -0.005 BTC
- new short average entry = 59,000
- unrealized P&L at 59,000 = 0

### Case E — Duplicate fill delivery

Apply a fill with fillId `F-001` twice.
- First application changes account state.
- Second application returns duplicate/already-applied and changes no numeric state.
- A second partial fill on the same order with a distinct fillId is accepted.

### Case F — Funding

Long 0.01 BTC, mark/notional 60,000 USDT, funding rate +0.01% under the convention that positive rate means longs pay shorts.
- Long funding cash flow = -0.06 USDT.
- Wallet and equity each decrease by 0.06 (holding mark and other values fixed).
- The same funding event replayed must not be applied twice.

### Case G — Liquidation equity

For any open position, calculate mark equity and immediate liquidation equity separately. Liquidation equity must deduct modeled close-side taker fee, spread, and adverse slippage. The exact numerical expected value is derived from the configured execution model; do not use a zero-cost mark as the final realized comparison.

## Grid-specific shared tests

Every grid variant must run the same account fixture suite plus:
1. Several grid buys then sells; reconcile every cash/fill event.
2. Price gaps across multiple levels; fills must obey the same conservative gap policy.
3. Grid reset with open inventory; quantity, entry basis, wallet balance, funding accrual, and P&L remain unchanged except for actual reset execution fills/costs.
4. Inventory cap reached; further exposure-increasing orders rejected and recorded.
5. Trend gate pauses buys; no hidden liquidation or P&L mutation.
6. REDUCE_ONLY permits closes but rejects exposure increases.
7. Terminal forced close leaves zero position and includes all close costs.
8. Snapshot frequency changes do not alter fills or ending account state.
9. Same input data/config produces byte-stable event ordering and numerically identical summary within documented floating-point tolerance.

## Capital profile decision for the research contract

Retain 10,000 USDT as the frozen strategy-comparison starting equity. Keep the existing 100-USDT PAPER runtime default as a separate operational profile. Both values must be explicit in run metadata. Do not change either default as part of this documentation-only review.

## Status

- Source inspection: complete for the listed files.
- Arithmetic test vectors: specified, not executed in C++.
- Code changes: none.
- Build/tests: not run in this review.
- Grid strategy port: not started.
- Historical / out-of-sample backtest: not run.
- Strategy profitability: not established.

## Next action

Implement the common ledger as a separate research/backtest accounting component or clearly separated account profile, with fill-ID idempotency and deterministic unit tests. Do not change the live/PAPER runtime accounting implicitly. Once the ledger tests pass, adapt each grid strategy to emit intents/events into the same simulator.
