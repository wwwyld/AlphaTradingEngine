# 2026-12-28 — Grid ledger and settlement deep review

## Scope and research questions

This review goes one level deeper than the initial grid-family survey. The focus is whether the external implementations can be trusted as accounting references, whether terminal inventory is honestly recognized, and what must be rebuilt for BTCUSDT perpetual in AlphaTradingEngine.

Questions:
1. Are grid fills represented as actual cash and inventory mutations, or inferred from aggregate trade counts?
2. Are open inventory and unrealized P&L visible throughout the run?
3. Does the backtest realize residual inventory at the end, including adverse exit costs?
4. Can the implementation be adapted to a 1x perpetual account with funding and margin constraints?

This remains source review only. No code was ported and no AlphaTradingEngine backtest was run.

## Sources and pinned revisions

### Dynamic Grid Trading (DGT)

- Repository: https://github.com/colachenkc/Dynamic-Grid-Trading
- Reviewed revision: `1cbfed11f398e797a6eebe6cade0f0970f2096c`
- Files:
  - https://github.com/colachenkc/Dynamic-Grid-Trading/blob/1cbfed11f398e797a6eebe6cade0f0970f2096c/src/grid_logic.py
  - https://github.com/colachenkc/Dynamic-Grid-Trading/blob/1cbfed11f398e797a6eebe6cade0f0970f2096c/src/dgt_backtest.py

### Fixed-Grid-Backtester

- Repository: https://github.com/tauseedzaman/Fixed-Grid-Backtester
- Reviewed revision: `751a032573d4aaf586fcd35acb3a3167624133bc`
- Files:
  - https://github.com/tauseedzaman/Fixed-Grid-Backtester/blob/751a032573d4aaf586fcd35acb3a3167624133bc/portfolio.py
  - https://github.com/tauseedzaman/Fixed-Grid-Backtester/blob/751a032573d4aaf586fcd35acb3a3167624133bc/position.py
  - https://github.com/tauseedzaman/Fixed-Grid-Backtester/blob/751a032573d4aaf586fcd35acb3a3167624133bc/exchange.py
  - https://github.com/tauseedzaman/Fixed-Grid-Backtester/blob/751a032573d4aaf586fcd35acb3a3167624133bc/execution.py
  - https://github.com/tauseedzaman/Fixed-Grid-Backtester/blob/751a032573d4aaf586fcd35acb3a3167624133bc/backtester.py
  - https://github.com/tauseedzaman/Fixed-Grid-Backtester/blob/751a032573d4aaf586fcd35acb3a3167624133bc/metrics.py

Retrieval date: 2026-12-28.

## Findings: Dynamic Grid Trading

### 1. Down-break call does not match the function signature

In `src/grid_logic.py`, `handle_down_break` accepts, after `money_input`, the arguments `grid_levels, initial_price, fee_pct`.

In `src/dgt_backtest.py`, the down-break call passes `max_price, grid_levels, initial_price, fee_pct` after `money_input`. This is one positional argument too many and shifts the intended values. When this branch is reached, Python raises a call-argument error rather than performing the intended settlement.

This is a source-level defect confirmed by comparing the pinned function definition and its caller. It has not been reproduced by executing the external repository.

### 2. Terminal settlement call supplies an unsupported keyword

The same runner calls `settle_last_grid_segment(..., max_price=max_price, ...)`. The pinned function definition does not declare a `max_price` parameter. Therefore the terminal settlement call raises an unexpected-keyword-argument error when the loop completes, unless the repository revision differs from the pinned source.

This is especially important: the error is on the normal end-of-run path, not only an unusual market condition.

### 3. Aggregate trade-count accounting is not a fill ledger

The implementation increments `trade_count` when a grid level is crossed, then estimates profit using formulas based on the count and grid parameters. It does not maintain a complete per-fill record containing side, quantity, actual fill price, commission, and the corresponding lot being closed.

A count of crossed levels is not sufficient to prove cash/inventory conservation. It can also obscure whether a sell had inventory available or whether a buy consumed the expected cash amount. The formula-based result must be reconciled against an independent event-by-event ledger before it can be trusted.

### 4. Capital contributions are mixed into the reported capital base

`fund_next_grid` uses remaining USDT to fund the next grid. If there is insufficient USDT, it increases `money_input` by the shortfall and resets USDT to zero. This models additional external capital contributions.

The final profit calculation subtracts the accumulated `money_input`, which is better than ignoring contributions, but the report does not provide dated cash-flow records or a money-weighted return. A hard-coded IRR exponent of `12 / 43` is not tied to the actual tested duration. The USDT-only percentage also excludes the marked value of COIN and must not be confused with total-account return.

### 5. Spot inventory only; no perpetual funding or margin model

The strategy accumulates `COIN` on downward grid resets and values it at the final close. The source does not model perpetual funding, maintenance margin, liquidation, or a 1x gross-exposure ceiling. A falling market can therefore accumulate spot inventory without the constraints required by the target perpetual account.

### DGT conclusion

DGT is a research idea, not a reusable backtest implementation in its current pinned form. Its boundary-reset concept can remain a candidate, but its execution runner and accounting must be independently rebuilt. Do not use its reported return as evidence of profitability.

## Findings: Fixed-Grid-Backtester

### 1. Stronger event-level accounting architecture

The fixed-grid implementation separates:
- `Position`: one open lot with quantity, actual entry fill, entry commission, total buy cost, and sell target.
- `ClosedTrade`: completed buy/sell cycle with both commissions, cash proceeds, and realized P&L.
- `FillEvent`: per-fill record with cash delta and rejection information.
- `Portfolio`: cash, open positions, realized trades, inventory, risk trackers, and equity snapshots.
- `Exchange`: fee, spread, and slippage calculations.
- `Execution`: explicit OHLC path assumptions.

Its core accounting identity is coherent for spot long positions:
- Buy cash outlay = quantity × actual buy fill + entry commission.
- Sell proceeds = quantity × actual sell fill − exit commission.
- Closed-trade P&L = sell proceeds − full buy cash outlay.
- Mark-to-market equity = cash + marked value of open inventory.

This structure is a useful architecture reference, not a drop-in strategy implementation.

### 2. Terminal force-close is a valuable acceptance feature

By default, the runner force-closes remaining lots at the final mark using taker fees and adverse slippage. This converts residual inventory risk into realized trade P&L and prevents win-rate statistics from silently excluding underwater bags.

For AlphaTradingEngine, terminal liquidation must be mandatory in the primary comparable result. A second mark-to-market-only view may be reported as supplementary information, but cannot replace the liquidated result.

### 3. Mark-to-market equity and liquidation equity should be separate

The portfolio equity snapshot is cash plus marked inventory value. It does not subtract the hypothetical cost of immediately liquidating all open positions (exit commission, spread, and slippage).

This is a valid mark-to-market convention, but it can overstate the equity that could actually be realized during stressed conditions. The target engine should report both:
- Mark equity: cash + position value at the selected mark.
- Liquidation equity: cash + estimated net proceeds after closing all positions under the configured adverse execution model.

Drawdown, exposure, and stop decisions should use the risk-appropriate equity definition, and the report must label the convention.

### 4. Risk checks are useful but need tightening

The fixed-grid portfolio supports max open lots, maximum deployed capital, minimum cash reserve, and maximum exposure. Its post-buy exposure check approximates the added invested value using buy cash cost. AlphaTradingEngine should instead calculate the actual post-fill marked notional and enforce gross exposure against current equity.

The current fixed-grid code is spot-long oriented. It has no funding, perpetual margin, liquidation, or maintenance-margin engine and must not be treated as satisfying the project's 1x perpetual risk contract.

### 5. OHLC path modes remain assumptions

The execution module provides optimistic, conservative, and candle-colour-based intrabar paths. These are explicit assumptions and better than silently selecting a favourable path, but OHLC bars do not reveal the true sequence of trades. The conservative mode should be the primary baseline; alternate paths should be sensitivity cases, not proof of actual fills.

### Fixed-grid conclusion

The best reusable contribution is its separation of fill model, position ledger, portfolio/risk manager, and reporting. Rebuild this architecture in C++17 and add perpetual-specific funding/margin constraints. Do not copy its spot-only assumptions.

## Proposed AlphaTradingEngine grid contract

A grid implementation must be event-driven and ledger-based. Each accepted fill must mutate cash and position state exactly once.

### Account and fill invariants

For a linear BTCUSDT perpetual model, define and document:
- Wallet balance / cash balance.
- Signed BTC position quantity.
- Average entry price or lot-level entries, with a single chosen accounting convention.
- Realized trading P&L.
- Unrealized P&L at mark price.
- Trading fees on every fill.
- Funding cash flow at each funding timestamp.
- Margin used, maintenance margin, and liquidation state.
- Gross notional exposure and exposure / equity ratio.

At minimum, each fill record must include timestamp, side, quantity, price, fee rate, fee amount, maker/taker classification, order/fill ID, and reason (grid level, reset, stop, or forced liquidation).

For every event, test the corresponding cash/position mutation and ensure no fill can be applied twice.

### Required equity views

1. Mark equity: wallet balance + unrealized P&L.
2. Liquidation equity: mark equity minus estimated close fees, spread, slippage, and any applicable close costs.
3. Net realized P&L: closed trading P&L after fees plus funding cash flows.
4. Unrealized P&L: current mark-to-market P&L, reported separately.

The final accepted headline return must use a documented terminal position policy. The default comparison should close all residual positions with adverse taker execution and include all exit costs.

### Risk state machine

The grid must have explicit states:
- ACTIVE: new grid orders may be generated subject to limits.
- REDUCE_ONLY: no exposure-increasing orders; only risk-reducing closes are permitted.
- PAUSED: no new orders; existing risk remains monitored.
- LIQUIDATING: close exposure under the configured liquidation policy.
- HALTED: terminal state after liquidation or an unrecoverable risk/data fault.

Transitions must be deterministic and tested. A grid reset must not silently reset or erase account inventory, realized/unrealized P&L, funding accrual, or risk history.

### Perpetual-specific limits

- Gross notional / liquidation equity must remain at or below 1.0x.
- Position risk must be bounded by the project's maximum 1% risk rule, with the exact loss-to-stop or stress-loss definition made explicit.
- Funding must accrue using the position notional and the sign convention of the selected exchange dataset.
- Maintenance margin and liquidation must be simulated before a strategy is eligible for comparison.
- A falling market must not cause unbounded inventory accumulation.
- Risk rejections, skipped grid levels, and forced reductions must be recorded and reported.

## Required deterministic tests before any grid backtest

1. One buy then one sell: verify quantity returns to zero and net P&L equals proceeds minus full buy cost.
2. Multiple grid buys: verify cash, quantity, average entry, and realized/unrealized P&L after each fill.
3. Partial sell / partial close: verify remaining quantity and proportional cost basis.
4. Fee test: verify entry and exit commissions are both charged exactly once.
5. Funding test: positive and negative funding rates, long and short positions, exact funding timestamps.
6. Gap-through-level test: ensure fill price follows the configured next executable price / gap policy, not an impossible idealized grid level.
7. Same-bar high/low ambiguity: conservative baseline and alternate-path sensitivity.
8. Grid boundary reset: preserve all account state and open positions; no artificial profit or principal creation.
9. Cash exhaustion: reject exposure-increasing orders without negative wallet balance.
10. 1x exposure boundary: accept a fill at the limit and reject one that breaches it.
11. Risk-state transition: ACTIVE → REDUCE_ONLY / PAUSED → LIQUIDATING → HALTED.
12. Terminal force-close: include taker fee, spread, slippage, funding through the final timestamp, and final quantity = 0.
13. Ledger reconciliation: opening balance + all cash deltas + funding = ending wallet balance, within numeric tolerance.
14. Invariance: changing reporting snapshot frequency must not change fills, ending balance, or final equity.

## What is and is not established

Established by source inspection:
- DGT's pinned runner contains argument mismatches in both down-break handling and terminal settlement.
- DGT estimates grid profit from aggregate crossing counts rather than a complete fill ledger.
- Fixed-Grid-Backtester provides a more useful spot ledger architecture and terminal force-close model.
- Fixed-grid mark equity excludes hypothetical liquidation costs and the implementation lacks perpetual funding/margin.

Not established:
- No external repository was executed in this review.
- No independent numerical reproduction of DGT's published results was performed.
- No strategy was ported into AlphaTradingEngine.
- No BTCUSDT perpetual backtest, out-of-sample test, or profitability claim was produced.

## Next research action

Before writing strategy code, define a minimal deterministic C++ ledger test suite and compare:
1. fixed grid,
2. dynamic boundary-reset grid,
3. ATR-adaptive grid,
4. trend-gated grid.

Keep the same ledger, fill model, 1x exposure cap, funding data, and terminal liquidation policy. Only after all four variants pass accounting tests should they enter the strategy head-to-head.

