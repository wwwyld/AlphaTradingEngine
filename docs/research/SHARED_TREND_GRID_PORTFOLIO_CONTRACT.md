# Shared Trend + Dynamic Grid Portfolio Contract

Status: implementation contract for Issue #22. This document does not claim that the combined portfolio has been implemented or backtested.

## Objective

Run the existing BTCUSDT trend sleeve and the dynamic support/resistance range-grid sleeve through one deterministic 1-minute execution engine. The engine must own exactly one equity balance, one open-position inventory, one aggregate stop-risk budget, one gross-notional/leverage limit, one fee/funding ledger and one drawdown series.

The current standalone `RegimePortfolioBacktest` and `DynamicRangeGridSimulator` are useful isolated baselines, but their results must not be added together or presented as a combined portfolio result.

## Decision and execution clocks

- Market data is preloaded local BTCUSDT USD-M 1m OHLCV. No network access or download is allowed during replay.
- Strategy features and regime decisions are computed only from fully closed 15m/1h/4h candles.
- A 15m trend signal becomes actionable at the first 1m bar whose open time is strictly later than the signal candle close time.
- A range-grid plan is revised only when a new fully closed H1 candle is available, and is actionable at the first 1m open strictly after that H1 close.
- The regime state used at a 1m open is the latest fully closed 15m decision. Unknown is fail-closed.
- Never use the current 1m candle high, low or close to make a decision executed at that same candle open.

## Routing

| Confirmed regime | New entries |
|---|---|
| Uptrend | Uptrend trend strategy only |
| Downtrend | Downtrend trend strategy only |
| Range | Dynamic support/resistance grid only |
| Unknown / invalid inputs | No new entries; cancel resting grid orders and execute the configured risk-off handoff |

A Range regime with an ineligible range height, insufficient net RR, or too few eligible levels stays flat. It must not silently fall back to Bollinger-band mean reversion. The existing range mean-reversion strategy remains available only as a separately named research baseline.

## One shared account

Initial research equity is 10,000 USDT. Defaults for the comparison are max aggregate stop-risk 1.0% of current marked equity and max gross notional 1.0x current equity.

For every candidate entry, calculate risk at its adverse stop fill including entry fee, exit fee and adverse stop slippage. Let:

- `openRisk` = sum of modeled stop-loss cash risk for every open trend and grid position;
- `candidateRisk` = modeled stop-loss cash risk of the candidate;
- `riskCap` = current marked equity multiplied by 0.01;
- `openNotional` = sum of absolute entry notional of every open position;
- `candidateNotional` = candidate quantity multiplied by adverse entry fill;
- `notionalCap` = current marked equity multiplied by 1.0.

An entry is permitted only when both `openRisk + candidateRisk <= riskCap` and `openNotional + candidateNotional <= notionalCap`, and all per-side / order-count constraints pass. No sleeve receives a separate risk allowance. If several entries become actionable on the same minute, use a documented deterministic priority (trend signal first, then grid orders sorted by distance-to-market and stable order ID) and re-evaluate remaining capacity after each fill. The priority must remain identical in all paired experiments.

Grid plan quantity is a requested maximum, not a bypass around the account budget. Size it down to remaining shared risk and notional capacity or skip it. A resized order must still pass its net RR test.

## Grid eligibility and costs

- Bounds are calculated from the configured trailing, closed-H1 window only.
- Range height is the absolute support/resistance difference and must pass the configured ATR-height floor.
- Each proposed level is assessed independently; a wide overall range cannot rescue an individually poor level.
- Every enabled level must have net reward/risk >= 2.5 after entry/exit fees, adverse entry/exit slippage, estimated holding-period funding and the configured safety margin.
- If fewer than the configured minimum number of levels pass, the whole grid plan is ineligible.
- No trades are opened merely to increase trade count.

## Handoff and inventory lifecycle

At the first actionable 1m open after a regime change:
1. Stop creating entries for the previous sleeve.
2. Cancel all pending grid orders from the previous range episode.
3. Apply the declared handoff policy to open inventory. The baseline experiment uses immediate market unwind at that 1m open with adverse slippage and taker fees. A delayed-unwind variant, if studied, must be a separate labelled ablation.
4. Preserve the original entry, stop, target, funding accrued and fee history until the position is closed. Never rewrite a filled position's geometry when H1 bounds change.
5. Start the new sleeve only after the previous episode's handoff actions have been processed. A new Range episode gets new order IDs and a fresh plan; it does not inherit old pending orders.

H1 plan revisions inside an uninterrupted Range episode may cancel/replace resting orders but must not reset positions, equity, accrued funding, realized PnL or drawdown.

## Unified event ledger

One append-only, timestamp-ordered portfolio ledger must contain, at minimum:

- signal/decision: source sleeve, regime, decision candle close, actionable timestamp, strategy/setup, reason and relevant feature snapshot;
- order lifecycle: placed, resized, blocked, filled, cancelled, rejected;
- position lifecycle: entry, stop, target, regime unwind, end-of-data unwind;
- cost events: entry/exit fee, entry/exit slippage, every funding settlement;
- account snapshots: cash/equity, realized PnL, unrealized PnL, open risk, gross notional, margin headroom and drawdown.

Every close must reconcile: `netPnl = grossPnl - entryFee - exitFee + signedFunding - any separately itemized costs`. Funding cash is booked once at settlement and must not be added again to equity at close.

## Paired experiments and walk-forward

- G0: existing trend sleeve only, replayed through the new common 1m account engine.
- G3: same trend signals plus dynamic range grid, through the same engine.
- Same data rows, warm-up, regime decisions, folds, initial equity, risk cap, leverage cap, fees, slippage, funding events, fill priority and end-of-fold liquidation policy.
- Use 30 chronological folds, each with 6 months training and 1 month OOS. Reset account state to 10,000 USDT at each OOS fold boundary; indicators may use pre-test warm-up data but no training-fold positions or cash may leak into OOS.
- Report each fold and aggregate: net return, max drawdown, profit factor, payoff ratio, win rate, exposure, trade count, grid fills/cycles, trend/grid contribution, fees, slippage, funding, regime-transition PnL, peak concurrent positions, peak open risk, peak gross notional and idle time.
- Repeat with 1.5x and 2.0x fee/slippage/funding stress. Do not select parameters on OOS results.

## Required deterministic tests

1. A trend position consumes the shared 1% risk budget; a grid fill that would exceed it is blocked or resized.
2. A grid position consumes the same risk budget; a trend entry that would exceed it is blocked or resized.
3. Combined trend + grid gross notional never exceeds 1.0x equity.
4. Same-minute candidate priority is deterministic and stable across repeated runs.
5. Range -> Uptrend / Downtrend / Unknown cancels resting grid orders and unwinds grid inventory at the first actionable 1m open.
6. A later Range episode cannot revive old order IDs or old inventory.
7. H1 bounds revision preserves open-position entry/stop/target and all accrued costs while reconciling only pending orders.
8. Funding at an exact 1m open is settled before decisions/fills at that open; funding after a position's exit is not charged.
9. Same-minute stop and target ambiguity resolves conservatively (stop first); gap-through stops fill at the adverse open.
10. Closed-candle timestamp assertions reject any look-ahead schedule.
11. OOS fold reset returns equity and inventory to the declared starting state with no cross-fold carry.
12. Every ledger trade reconciles to the account equity delta and aggregate fees/funding.

## Completion gates

- Gate A: common engine and deterministic tests compile and pass.
- Gate B: G0 and G3 paired OOS replay succeeds on the local preloaded dataset.
- Gate C: all 30 fold reports and cost-stress reports are present and internally reconciled.
- Gate D: inspect full ledger samples around every regime transition and the largest drawdown before drawing performance conclusions.

CI success alone is not evidence of strategy profitability. Do not merge PR #21 or describe G3 as superior until all gates pass.
