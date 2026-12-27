# Strategy Research Ledger

> Purpose: preserve external strategy research, source-code review findings, reproduction status, and handoff instructions so another AI or developer can continue without relying on chat history.

## Project constraints

These are research constraints, not claims that any strategy has passed validation.

- Instrument: BTCUSDT perpetual.
- Strategy implementation target: C++17. Python may be used for research inspection or independent analysis, but not as the production strategy implementation.
- Initial capital: 10,000 USDT.
- Maximum risk per trade: 1% (must be precisely defined by the engine's risk model).
- Maximum leverage / gross exposure: 1x.
- Historical market data: use the locally preloaded BTC 1-minute dataset; no runtime historical-data downloads.
- Backtest P&L must account for trading fees, slippage, and perpetual funding.
- Current permitted modes: offline backtest and simulation only. No live order submission.
- Do not optimize toward a target monthly return at the expense of out-of-sample robustness.

## Research status vocabulary

Every strategy must use one of these states:

| State | Meaning |
|---|---|
| Candidate | Identified, not yet source-reviewed |
| Source reviewed | Relevant source files inspected; no independent reproduction yet |
| Rule specified | Entry, exit, sizing, and execution timing documented |
| Ported | Implemented in the C++ engine |
| Unit-tested | Deterministic rule tests pass |
| Backtested | Run on the project's frozen local dataset and cost model |
| Out-of-sample tested | Evaluated on data not used for design/selection |
| Stress-tested | Costs, delay, slippage, funding, and other adverse conditions tested |
| Accepted | Meets predeclared acceptance criteria; evidence linked |

A GitHub README, author's equity curve, notebook, or chat summary is not proof of a strategy's profitability. Never promote a strategy's status without artifacts and reproducible evidence.

## Current research index

| Strategy family | Candidate | Current status | Important caveat |
|---|---|---|---|
| Turtle / Donchian | 20/10 | Source/research review in progress | Must distinguish original System 1 filters from simplified channel breakout |
| Turtle / Donchian | 55/20 | Source/research review in progress | Must verify prior-bar channel and execution timing |
| Time-series momentum | 12-month | Source reviewed (external framework) | Multi-asset futures evidence is not BTC perpetual evidence |
| Time-series momentum | 1/3/12-month blend | Source reviewed (external framework) | Must test weighting and signal lag independently |
| Trend pullback | ADX + EMA | Candidate/source notes | Many public examples are long-only |
| Volatility expansion | ATR expansion + breakout | Candidate/source notes | Check volume filters and intrabar execution |
| Bollinger | Bandwidth expansion | Candidate/source notes | Distinguish volatility expansion from mean reversion |
| Mean reversion | Bollinger + RSI | Candidate/source notes | Trend-regime losses are a key risk |
| Grid | Fixed arithmetic grid | Source reviewed (external backtester) | Spot implementation; inventory and OHLC execution assumptions need adaptation |
| Grid | Dynamic boundary-reset grid | Source reviewed (external implementation) | Spot-only accounting; reset/settlement ledger needs independent reconciliation |
| Grid | ATR-adaptive trend-gated grid | Source reviewed (external implementation) | Same-close fill timing must be corrected before evaluation |
| Statistical arbitrage | Z-score / cointegration pairs | Source reviewed (external crypto-futures framework) | Requires two instruments; funding/liquidation incomplete; defer under BTC-only data contract |

This table is deliberately conservative. It does not claim that all candidates have been fetched, independently reproduced, ported, or backtested.

## Mandatory review checklist

1. Record repository URL, commit SHA, file paths, license, and retrieval date.
2. Read the actual implementation, not only its README or marketing description.
3. Translate the code into explicit mathematical entry, exit, sizing, and position-state rules.
4. Check rolling-window boundaries and whether the current bar is accidentally included in a breakout threshold.
5. Check indicator warm-up, missing data, timezone, candle close semantics, and resampling boundaries.
6. Check look-ahead bias, survivorship bias, parameter selection leakage, and use of synthetic/fallback data.
7. Define when a signal becomes known and the earliest executable price/time. A close-confirmed signal must not fill at the same already-observed close unless a closing-auction model is explicitly implemented.
8. Define stop/target precedence when both are touched within one 1-minute bar. If OHLC cannot determine order, use conservative assumptions or finer data.
9. Include maker/taker fees as appropriate, spread, slippage/market impact, funding, and liquidation constraints.
10. Compare against BTC buy-and-hold and a random-entry / matched-exposure baseline.
11. Attribute results by year, quarter, month, and market regime (uptrend, downtrend, range).
12. Run out-of-sample / walk-forward tests and cost/delay stress tests.
13. Preserve the original strategy separately from corrected and optimized variants.
14. Record negative results and reasons for rejection.

## Standard experiment contract

Unless a documented experiment explicitly states otherwise:

- Same frozen local BTCUSDT 1-minute source data and identical date range for all competitors.
- Initial equity 10,000 USDT; maximum leverage 1x; risk budget no more than 1% per trade.
- Same fee schedule, slippage model, funding data, fill model, and liquidation rules.
- Higher timeframes are aggregated from the same 1-minute source with no future-bar leakage.
- Signals are evaluated only after the relevant candle closes.
- Execution occurs at the next available modeled price, not retroactively at the signal candle close.
- Report net return, annualized return where meaningful, max drawdown, Sharpe/Sortino with stated conventions, profit factor, expectancy, win rate, average win/loss, exposure, turnover, trade count, longest losing streak, and fee/funding contribution.
- Segment performance by market regime and calendar period.
- Stress at 2x and 4x baseline transaction costs, execution delay, and adverse slippage; report funding sensitivity.
- Keep all data versions, configs, code revisions, and run artifacts traceable.

## How an AI agent should continue

1. Read this file first, then the dated research logs in this directory.
2. Verify every external source against its current repository state. Record commit SHA and exact files read.
3. Treat all previous research notes as leads, not unquestionable facts. Re-fetch source before relying on a specific implementation detail.
4. Do not edit strategy or engine code during source-research phases unless explicitly asked.
5. Do not run or claim a backtest unless the actual engine, frozen data, configuration, and output artifacts were used.
6. Add a new dated log rather than silently rewriting historical conclusions. Correct errors with a dated correction note.
7. Update the status table only when evidence supports the transition.
8. Never enable live trading as part of strategy research.

## Log format

Each dated log should include:

- Scope and research question
- External repositories/papers and exact URLs
- Commit SHA / version and files inspected
- Extracted rules (entry, exit, sizing, execution)
- Source-level defects or caveats
- What has and has not been independently reproduced
- Proposed porting contract
- Next actions
- References and retrieval date

## Directory map

- `README.md`: project constraints, status definitions, review checklist, and AI handoff.
- `2026-12-28-source-review.md`: initial consolidated source-review record for Turtle/Donchian and TSMOM.
- `2026-12-28-grid-and-stat-arb-review.md`: source-level review of fixed/dynamic/adaptive grids and crypto-futures cointegration pairs.
- `2026-12-28-grid-ledger-deep-review.md`: deeper review of DGT call/settlement defects, fixed-grid accounting, liquidation equity, and the proposed perpetual grid ledger contract.
- `2026-12-28-engine-ledger-compatibility-audit.md`: audit of AlphaTradingEngine's current account/fill/PnL code, 100-vs-10,000 USDT profile separation, fill idempotency, and deterministic perpetual ledger fixtures.
