# Dynamic Range Grid: Walk-Forward Integration Contract

Status: integration design; no performance claim and no historical grid result yet.

## Why integration is not a one-line strategy switch

The current regime walk-forward path consumes 15m/1h/4h series and sends every Range entry through `RangeMeanReversionStrategy`. The offline runner currently loads those three intervals, not the required 1m execution series. `RangeGridSimulator` consumes 1m OHLCV and one frozen `RangeGridPlan`; it deliberately terminates that plan after a regime invalidation. It cannot yet roll support/resistance forward while preserving resting orders, inventory, funding, and equity. Passing a 15m series to it, restarting it at every H1 update, or treating each restart as a fresh account would produce invalid fills or reset risk.

## Required integration shape

1. Load and validate local `BTCUSDT_1m.csv` alongside 15m/1h/4h. No network access in the backtest. Require aligned timestamps, sorted unique candles, and complete 1m coverage for each OOS test interval plus its warm-up.
2. Keep the existing causal regime classifier as the sole regime source. A regime decision made from a closed H1 candle becomes actionable only at the next 1m candle open after that H1 close. Map each 1m candle to the most recent already-closed H1 decision; never forward-fill a future H1 label.
3. For every OOS fold, use the training interval only to select declared grid parameters and cost assumptions. The OOS fold starts with the fold's starting equity, no inherited position, no inherited pending order, and a clean inventory ledger. Earlier candles may warm indicators and the dynamic bounds estimator but may not create OOS fills.
4. Within an OOS Range episode, update support/resistance only at a completed H1 decision boundary, using closed candles strictly preceding the next actionable 1m open. Reconcile old orders against the new plan: cancel obsolete orders, preserve live positions and their original stops/targets, and add only newly approved levels. Do not silently reset positions, fees, funding, or inventory when bounds move.
5. On Range -> Uptrend/Downtrend/Unknown, cancel all resting grid orders and apply the explicit inventory-unwind policy at the first actionable 1m open. The old grid episode is terminal. A later Range label starts a new episode with a newly estimated plan.
6. Share one equity/risk ledger across trend and grid sleeves. Aggregate open risk and notional across both sleeves against the 1% equity risk budget and 1x gross leverage cap. No independent 1% budget per sleeve.
7. Set per-level eligibility using the user's RR floor of 2.5 after round-trip fees, adverse entry/exit slippage, expected holding-period funding, and safety margin. Grid height is dynamic `abs(resistance-support)`; reject narrow ranges when spacing cannot clear costs or fewer than the minimum number of levels pass. Rejected Range state means flat, never mean reversion.
8. Record order lifecycle and portfolio accounting in one timestamped ledger: bounds/version, grid spacing, level, place/cancel/block/fill, maker/taker assumption, fees, slippage, funding, inventory, stop/target/unwind, realized and marked equity, and reason. Until maker/taker and partial-fill assumptions are modeled, label the current all-taker OHLC simulator as conservative research approximation.
9. Report fold-level and aggregate returns, max drawdown, profit factor, payoff ratio, win rate, exposure, grid fills/cycles, fees, funding, cost stress at 1.5x/2x, and regime transition outcomes. Keep G0 (grid disabled) as the paired control; all variants share identical folds and costs.

## Implementation gates

- Gate A: 1m local cache loading, coverage/alignment validation, and deterministic timestamp mapping tests.
- Gate B: stateful grid episode engine that can roll bounds without resetting inventory/equity; tests for cancel/replace, Range exit, re-entry, funding at exact 1m open, and no lookahead.
- Gate C: shared trend+grid portfolio risk/equity accounting and OOS fold reset tests.
- Gate D: G0/G1/G2/G3 tournament, detailed grid ledger, 30-fold WFO and 1.5x/2x cost stress.
- Gate E: inspect artifacts and trade ledger before interpreting results.

Do not trigger the historical-backtest workflow before Gates A-C pass. A skipped workflow is not a backtest result. No live orders are part of this work.
