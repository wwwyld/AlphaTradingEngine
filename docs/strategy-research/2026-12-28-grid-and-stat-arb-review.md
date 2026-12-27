# 2026-12-28 — Grid and Statistical-Arbitrage Source Review

## 1. Scope and evidence boundary

This log records a source-level review of three grid-trading repositories and one crypto-futures pair-trading framework.

This is **not** an AlphaTradingEngine backtest, not a C++ port, and not evidence that any strategy is profitable. The repositories are mutable; the commit SHAs below identify the exact default-branch snapshots inspected during this review.

Project constraints remain those in the parent `README.md`: BTCUSDT perpetual, C++17 production implementation, 10,000 USDT initial capital, maximum 1x exposure, no more than 1% risk per trade, local preloaded BTC 1-minute data, fees/slippage/funding included, offline/simulation only.

## 2. Grid candidate A — Dynamic Grid Trading (DGT)

Repository: https://github.com/colachenkc/Dynamic-Grid-Trading  
Paper: https://arxiv.org/abs/2506.11921  
Inspected default-branch commit: `1cbfed11f398e797a6aeebe6cade0f0970f2096c`  
Files inspected:
- `src/config.py`
- `src/grid_logic.py`
- `src/dgt_backtest.py`
- `README.md`

### 2.1 What the implementation does

The configuration is for `BTCUSDT_spot`, minute candles from 2021-01-01 through 2024-07-31, a list of percentage grid sizes, 2/3/5/7/10 levels per side, grid principal 100, and fee percentage 0.0008.

The grid is centered on a starting price. Grid spacing is a percentage of the center price. Price moves through grid levels and increments/decrements a level index and trade counter. When price breaks the upper or lower boundary, the implementation settles/rebalances the grid and resets a new grid around the break price.

This is a **dynamic grid reset** approach, not simply a static buy-low/sell-high grid.

### 2.2 Source-level concerns

1. **Spot, not perpetual.** The configured instrument is `BTCUSDT_spot`. There is no perpetual funding model, margin model, liquidation model, or short perpetual inventory accounting in the inspected code.
2. **Intrabar path assumption.** The backtest constructs each minute's path as `Open → Low → High → Close`. OHLC data does not establish that this was the actual sequence. This can change which grid levels are touched and in what order.
3. **Boundary reset and settlement are custom accounting.** `handle_up_break`, `handle_down_break`, and `settle_last_grid_segment` contain bespoke cash/coin calculations. These need independent ledger reconciliation against a trade-by-trade simulator before reuse.
4. **Downside inventory accumulation.** On a lower-bound break, `handle_down_break` adds coin inventory. A persistent decline can therefore create substantial base-asset exposure. The inspected code does not show a hard 1x exposure cap or a 1% per-trade risk control.
5. **Fee approximation.** Profit helper formulas subtract `fee_pct * 2`; verify exact fee application, notional basis, and whether all settlement/rebalancing legs are charged consistently.
6. **Hard-coded annualization.** The result field computes IRR using exponent `12 / 43`. This is tied to an assumed test duration and should not be generalized without deriving the actual elapsed time.
7. **Funding and execution costs.** No perpetual funding is modeled; the inspected config only exposes a fee percentage. Spread, queue position, partial fills, market impact, and liquidation are not represented in the inspected strategy logic.

### 2.3 Research judgment

Keep DGT as a candidate for a controlled comparison of **static grid vs boundary-reset grid**. Do not port its accounting formulas directly. First rebuild its state transitions in a transparent cash/inventory ledger and test each transition with hand-calculated cases.

The paper reports BTC/ETH minute-data experiments and outperformance claims. Those are author-reported research results, not reproduced results in this project. See the paper link above.

## 3. Grid candidate B — Fixed-Grid-Backtester

Repository: https://github.com/tauseedzaman/Fixed-Grid-Backtester  
Inspected default-branch commit: `751a032573d4aaf586fcd35acb3a3167624133bc`  
Files inspected:
- `grid_strategy.py`
- `execution.py`
- `portfolio.py`
- `position.py`
- `README.md`

### 3.1 Useful design ideas

- Arithmetic grid levels with binary-search level-crossing lookup.
- Separate strategy, execution, portfolio, position, and metrics modules.
- Cash + mark-to-market inventory equity accounting.
- Explicit limits for maximum open positions, capital deployed, minimum cash reserve, and exposure percentage.
- Three explicit OHLC execution assumptions: optimistic, conservative, and intrabar heuristic.
- Buy and sell fills are represented as events and closed trade records; README warns that grid win rate can be misleading because losses may remain in open inventory until force-close.

This is a useful **backtester architecture reference**, even though it is a spot grid and not a ready-to-use perpetual strategy.

### 3.2 Critical execution caveat

The code makes the ambiguity visible instead of hiding it:

- Mode A intentionally visits high before low and is optimistic; use only as an upper bound.
- Mode B visits only the wick in the open-to-close direction. It is conservative but can omit real fills on the opposite wick, so it is a lower-bound convention, not a reconstruction of the true path.
- Mode C uses a candle-colour-dependent path heuristic (O-L-H-C or O-H-L-C). It is deterministic, but still an assumption, not observed tick data.

No OHLC-only mode can know the true intrabar order of high and low. AlphaTradingEngine should use its 1-minute data as the base execution series and state clearly what uncertainty remains inside each minute.

### 3.3 Porting ideas

Reuse the separation of concerns, not the Python implementation:
- `GridLevelGenerator`
- `GridEventDetector`
- `ExecutionPathModel`
- `CashInventoryLedger`
- `GridRiskLimits`
- `ClosedTradeLedger`

Every fill must update cash, quantity, commission, and realized/unrealized P&L. Equity must equal cash plus marked inventory value (with contract-specific unrealized P&L for perpetuals). Grid orders must be rejected when they breach cash, inventory, exposure, or risk limits.

## 4. Grid candidate C — BTC Adaptive Grid Research

Repository: https://github.com/Mishit18/btc-adaptive-grid-research  
Inspected default-branch commit: `3d02578308a53c09150c1552896cf4a7819db47e`  
Files inspected:
- `src/btc_grid/features.py`
- `src/btc_grid/backtest.py`
- `src/btc_grid/walk_forward.py`
- `README.md`

### 4.1 Strategy outline

- ATR percentage is calculated from a 24-bar rolling mean of true range divided by close.
- Fast/slow EMAs (spans 24 and 96) create a trend measure.
- Grid spacing is the maximum of a minimum spacing and ATR percentage times a multiplier.
- Grid center is reset when the price reaches the outer grid level.
- The strategy starts with a configurable base-asset inventory, limits maximum inventory, pauses buys in a sufficiently negative trend, and halts after a configured drawdown threshold.
- A chronological 70/30 split is used for parameter selection and test evaluation.

### 4.2 Important source-level concerns

1. **Same-bar close execution risk.** The backtest computes features from the current row's close, derives the grid level from that same close, and executes simulated trades at that same close. This is not a defensible next-available-price model for a decision that requires the current candle's close. A corrected experiment should shift decisions and fill no earlier than the next 1-minute bar's modeled executable price.
2. **Current-bar feature use.** The ATR and EMA features include the current row. This is not automatically look-ahead if the signal is evaluated after that candle closes, but it becomes look-ahead/optimistic when the same close is also used as the fill.
3. **Drawdown halt semantics.** The circuit breaker sets `halted = True` but the inspected backtest does not liquidate existing inventory. This can be a valid stop-new-orders policy, but it is not a full liquidation stop. The distinction must be explicit.
4. **Spot-only accounting.** Cash and base inventory are modeled. There is no perpetual funding, margin, liquidation, or short exposure.
5. **Walk-forward is a single chronological split.** The inspected function selects parameters on the first 70% and evaluates the last 30%. This is a holdout split, not repeated rolling/anchored walk-forward validation.
6. **Buy-and-hold comparator cost asymmetry.** The benchmark deducts an entry fee but does not visibly model a terminal liquidation fee in the inspected function. Comparisons should use the same entry/exit accounting convention.
7. **No queue/partial-fill model in README.** The README explicitly states that paper fills do not model queue position, partial fills, or market impact. This limits live-execution realism.

### 4.3 Research judgment

This repository is a useful candidate for **ATR-adaptive spacing + trend-aware buy pause + inventory cap**. Its current close-to-close fill timing must be corrected before treating its backtest as credible. The 70/30 split and README-reported smoke test do not establish profitability; the smoke test validates data-stream and paper plumbing, not strategy edge.

## 5. Statistical-arbitrage candidate — Crypto futures cointegration pairs

Repository: https://github.com/poliroika/cointegration-pair-trading-backtesting-framework  
Inspected default-branch commit: `19a12cd3910596c4b5c656fc6b3affd34d558ccf`  
Files inspected:
- `src/pair_trading/cointegration.py`
- `src/pair_trading/backtester.py`
- `README.md`

### 5.1 Strategy outline

- Screens pairs using Engle–Granger cointegration tests and ADF diagnostics.
- Estimates a hedge ratio using OLS.
- Builds a spread from log prices and calculates rolling z-scores.
- Generates discrete long-spread / short-spread / flat positions.
- Executes close-generated signals on the next bar by shifting the signal position.
- Applies transaction fees and slippage to two-leg turnover.
- Reports gross exposure, net exposure, and hedge-ratio exposure.
- Includes benchmarks such as buy-and-hold legs, no-trade, and simple mean reversion without cointegration filtering.
- Provides calendar walk-forward tooling and a Freqtrade approximation.

### 5.2 Important findings and limitations

1. **Not a BTC-only strategy.** It requires at least two instruments and simultaneous price series. The current AlphaTradingEngine research data contract specifies BTCUSDT only. This strategy cannot be directly evaluated without explicitly expanding the data universe and portfolio contract. Do not silently fetch a second asset or mix datasets.
2. **Hedge-ratio-adjusted is not necessarily dollar-neutral.** The README explicitly says its sizing is not strict dollar-neutral and reports gross/net/hedge-ratio exposure. The project must impose its own 1x gross exposure limit.
3. **Next-bar execution is a useful pattern.** The inspected backtester shifts close-generated signals by the configured execution lag (default one bar), avoiding same-bar close-to-close fills.
4. **Cointegration is not sufficient.** The README reports mixed pair outcomes after costs: one pair positive and another negative. It explicitly cautions that statistical cointegration alone does not guarantee profitable crypto pairs trading.
5. **Funding/liquidation are incomplete.** The README identifies funding, liquidation, latency, and depth as not fully modeled. Therefore it is not a complete perpetual-futures simulator.
6. **Pair screening and multiple testing.** Screening many combinations creates selection bias. The full pair-selection procedure must be repeated using training data only inside each walk-forward fold, with multiple-testing controls and a truly untouched evaluation window.
7. **Hedge-ratio stability.** Static OLS beta can become stale. Rolling beta can adapt but introduces estimation noise and must be fitted only on past data.
8. **Stationarity diagnostics are conditional evidence.** ADF/Engle–Granger results depend on sample window, lag selection, structural breaks, and multiple testing. A low p-value is not a trading signal and does not ensure the spread will remain stationary.
9. **Universe mismatch.** Results from altcoin pairs such as DOGE/AVAX or XRP/LTC cannot be used as evidence for BTCUSDT single-instrument strategies.

### 5.3 Research judgment

Keep cointegration pairs as a separate **multi-asset research track**, not part of the immediate BTC-only strategy tournament. First decide whether AlphaTradingEngine is allowed to ingest a fixed, versioned second-instrument dataset. If not, defer this family. A BTC-vs-ETH pair experiment would still require a new data contract and portfolio-level two-leg risk accounting.

## 6. Cross-strategy conclusions

### Grid strategies

The core risk is inventory accumulation, not just losing closed cycles. Any comparison must mark open inventory to market and include terminal liquidation costs. A strategy with a 95% win rate can still lose money if a small number of unresolved positions carry large losses.

Required grid metrics:
- realized P&L and unrealized P&L separately;
- ending inventory quantity and notional;
- maximum inventory fraction / gross exposure;
- cash reserve and capital deployed;
- number of rejected orders due to risk limits;
- floating drawdown while inventory is open;
- terminal liquidation P&L and fees;
- performance in uptrend, downtrend, and range regimes;
- funding paid/received for perpetual positions.

### Statistical arbitrage

The core risk is that a historical relationship breaks. Pair screening, hedge-ratio estimation, z-score normalization, and trading must all be strictly causal and repeated inside each training fold. A pair should be rejected if it only looks stationary over a full sample that includes the test period.

## 7. Candidate status updates

| ID | Candidate | Status after this review | Next action |
|---|---|---|---|
| G01 | Fixed arithmetic grid | Source reviewed | Rebuild ledger and compare OHLC fill modes |
| G02 | Dynamic boundary-reset grid | Source reviewed | Reconcile reset/settlement formulas with trade ledger |
| G03 | ATR-adaptive trend-gated grid | Source reviewed | Correct same-close execution before any evaluation |
| S01 | Z-score / cointegration pairs | Source reviewed | Decide multi-asset data scope; inspect walk-forward screening and multiple-testing controls |

No candidate above is ported, independently backtested in AlphaTradingEngine, out-of-sample accepted, or stress-tested.

## 8. Proposed next steps

1. Inspect the fixed-grid repository's complete accounting and metrics implementation, especially force-close behavior and fees.
2. Write hand-calculated tests for a single grid buy/sell cycle, gap through multiple levels, insufficient cash, max inventory, and end-of-test liquidation.
3. Define three fair grid variants: fixed spacing, ATR spacing, and dynamic boundary reset. Keep risk controls identical across variants.
4. Correct adaptive-grid timing to close signal → next 1-minute executable price.
5. Decide whether the research data contract remains BTC-only. If so, defer pairs trading; if expanded, version and freeze the second instrument's data and add portfolio-level risk.
6. Do not implement any strategy until the source-review backlog and execution contracts are approved.

## 9. Retrieval and verification

Retrieved/reviewed: 2026-12-28. Exact inspected repository snapshots are identified by the commit SHAs above. No strategy was executed in AlphaTradingEngine during this review.
