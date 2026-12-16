# Range Grid Strategy: Dynamic Support/Resistance Height Gate

Status: research specification; not enabled in the trading engine.

## Core rule

A grid is eligible only when the absolute distance between the independently estimated range resistance and support is wide enough to pay for the complete grid cycle after execution costs. A narrow range is a no-trade state, not a reason to compress grid spacing.

Let:

- (R_t): resistance estimated from candles fully closed by decision time (t).
- (S_t): support estimated from candles fully closed by decision time (t).
- (H_t = |R_t-S_t|): dynamic range height.
- (A_t): ATR measured on the same decision timestamp.
- (N): number of grid intervals.
- (g_t = H_t/N): grid spacing.

The support/resistance estimator must be causal: no future candles, no current unfinished H1/H4 candle, and no pivot that requires future bars to confirm. Candidate estimator versions (rolling swing clusters, confirmed pivot clusters, and volume-at-price if reliable volume data is available) must be compared as separate ablations. Do not blend them silently.

## Eligibility gate

Require all of the following before placing the first grid order:

1. The regime state machine has confirmed Range (not candidate/pending/Unknown).
2. Both support and resistance are valid, finite, and (R_t>S_t).
3. (H_t) exceeds a volatility floor: (H_t/A_t \geq k_{ATR}).
4. The proposed grid spacing covers the round-trip cost hurdle with a safety margin:
   (g_t/P_t \geq 2 f_{taker/maker}+s_{entry}+s_{exit}+c_{funding}+m).
   Use the actual configured maker/taker fee assumptions for each fill path; do not assume every limit order is maker.
5. The expected net edge per completed grid cycle is positive after fees, slippage, funding and any inventory unwind cost.
6. The proposed inventory and worst-case one-sided fill sequence remain within the configured notional, leverage and loss limits.
7. Every permitted grid entry has enough *directional reward room* to meet the configured minimum reward/risk ratio after costs. The current project target is RR >= 2.5; treat it as a hard eligibility constraint, not a value to relax to make more grids pass.

### Range-height and RR geometry

Range height is necessary but not sufficient. For each candidate entry level i, define its planned take-profit T_i and its invalidation stop L_i from the same frozen support/resistance snapshot. For a long, T_i must be above entry E_i and L_i below E_i; for a short, T_i must be below E_i and L_i above E_i. Compute distances in executable prices, including the stop buffer outside the relevant range boundary.

- Gross reward distance: D_reward = |T_i - E_i|.
- Gross risk distance: D_risk = |E_i - L_i|.
- Net reward after expected exit/entry fees, slippage and funding: R_net_i, converted to quote currency for the planned quantity.
- Risk amount to stop after adverse execution costs: Risk_net_i, also in quote currency.

Require R_net_i / Risk_net_i >= RR_min (2.5 by default) for every entry level that can actually be enabled. If the grid cannot define a credible stop/invalidation and target for a level, that level is not tradable. Do not calculate RR using grid spacing alone while ignoring the loss incurred if the range breaks.

For a symmetric grid whose outer levels are used, the full height H_t must also cover the planned target distance, stop buffer beyond the boundary, and the minimum RR geometry. A useful necessary-condition check is:

    available_net_reward_i >= RR_min * worst_case_net_risk_i

This must be evaluated per level and side; passing a range-wide H/ATR test does not imply every order passes RR. The grid is created only if at least one explicitly defined set of grid levels passes all per-entry RR checks and the aggregate inventory stress test. Prefer requiring all enabled levels to pass; do not silently place low-RR orders in inner levels.

Report the minimum, median and distribution of per-entry net RR, plus the percentage of proposed levels rejected by the RR gate. The ledger must record E_i, T_i, L_i, R_net_i, Risk_net_i and realized RR for every filled entry.

The cost hurdle is evaluated in price-return terms. Funding is position-duration dependent, so it must be estimated over the expected holding interval and stress-tested; it is not a constant fee silently added to every fill.

The initial (k_{ATR}), safety margin (m), grid count (N), and range estimator are research parameters, not production truths. Select them only on training windows and freeze them throughout each corresponding OOS month. Include a no-grid outcome whenever the gate fails.

## Grid operation and regime handoff

- Build grid levels inside ([S_t,R_t]), not outside the observed range.
- Re-estimate bounds only at a defined closed-candle cadence. Do not move levels intrabar.
- Cancel unfilled orders when Range confirmation is lost.
- On transition to Uptrend, Downtrend, or Unknown: stop adding inventory immediately; cancel remaining entry orders; manage existing inventory under a predeclared unwind/hedge/timeout policy. Never assume a free instant liquidation at a favorable price.
- Cap total inventory, net directional exposure, per-level quantity and consecutive fills on one side.
- Simultaneous stop/target or multiple-level touches within one 1m candle require conservative ordering or lower-timeframe/tick evidence. Do not award favorable fills by default.

## Tournament plan

All variants use identical data, timestamps, fees, slippage, funding, risk budget, and fold boundaries:

- G0: no grid (control; existing trend-only routing remains unchanged).
- G1: fixed-percent spacing, but only after the same dynamic support/resistance height gate.
- G2: ATR-scaled spacing, same bounds and gate.
- G3: ATR-scaled spacing plus causal dynamic bounds.
- Optional G4: G3 plus alternate inventory-unwind policy, tested only after G3 is stable.

Use the repository's preloaded BTCUSDT USD-M 1m archive. Aggregate/align higher timeframes without look-ahead. Keep the existing 6-month train / 1-month OOS, 30-fold walk-forward design. Report aggregate OOS net return, positive folds, max fold drawdown, profit factor, trade/grid-cycle count, fees, funding, slippage, time-in-market, inventory peaks, range-height distribution, gate pass rate, and transition-unwind PnL. Also report 1.5x and 2.0x execution-cost stress. No parameter changes inside an OOS fold.

## Required event ledger

One row per order/fill/cancel/unwind event, with: fold, event timestamp, regime and confirmation state, support, resistance, height, ATR, height/ATR, grid count, spacing, level, order side/type/quantity/price, order lifecycle, fill price, maker/taker classification, fee, slippage, funding allocation, inventory before/after, average inventory price, realized/unrealized/net PnL, cancellation/unwind reason, and equity.

## Acceptance rule

A grid variant is not accepted because it earns gross spread. It must beat the no-grid control on net OOS results without unacceptable drawdown or inventory tail risk, remain viable under cost stress, and show gains across folds rather than relying on a few exceptional months. If no variant passes, Range remains no-trade; do not fall back automatically to the previously tested Bollinger mean-reversion strategy.
