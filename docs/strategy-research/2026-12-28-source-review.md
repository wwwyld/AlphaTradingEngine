# 2026-12-28 — External Strategy Source Review

## 1. Scope

This log consolidates the strategy-research work recorded in the ChatGPT research session on 2026-12-28.

Research questions:

1. What are the actual rules and failure modes of Turtle/Donchian trend following?
2. How should time-series momentum (TSMOM) be represented and evaluated for BTCUSDT perpetual?
3. What source-code defects can make a plausible backtest test the wrong signal?
4. What should be reviewed next before any strategy is ported to AlphaTradingEngine?

**Evidence boundary:** this is a source/research review, not a project-engine backtest. No strategy in this log is approved, proven profitable, or ready for live trading. Repository default branches can change; a future reviewer must record exact commit SHAs and re-fetch the files.

## 2. Turtle / Donchian breakout

### 2.1 Candidate repositories

- https://github.com/Springf/turtle-trading-backtester
- https://github.com/NETCATSRL/turtletrader
- https://github.com/JustinJuYue/Turtle_Trading_System
- https://github.com/CoenTan/Donchian-Breakout-Strategy-with-Turtle-Trading-System-2
- https://github.com/vrajvyas14/donchian-channel-backtester
- https://github.com/JamesRPowell/Donchain-Breakout

These are candidate implementations for inspection, not endorsements. Some use Python, Backtrader, yfinance, or other external data/runtime assumptions. Production strategy implementation for this project remains C++17.

### 2.2 Canonical rule outline to verify

The commonly described original Turtle framework contains two systems:

| Component | System 1 | System 2 |
|---|---:|---:|
| Entry channel | 20 trading days | 55 trading days |
| Exit channel | 10 trading days | 20 trading days |
| Volatility unit | N, a 20-day smoothed true range | Same |
| Initial stop | 2N | 2N |
| Add-on spacing | 0.5N | 0.5N |
| Maximum pyramided units | 4 | 4 |

Important qualification: this table is a compact outline, not a complete reproduction of the original Turtle rules. System 1 includes a prior-breakout filter and a rule for taking a 55-day breakout after a skipped 20-day breakout. The original position-sizing and portfolio-level correlation/risk rules also need authoritative verification before implementation.

Do not call a plain Donchian 20/10 or 55/20 implementation a complete original Turtle system unless those additional rules and position-sizing conventions are implemented.

### 2.3 Research implications

- Trend-following systems can have low win rates and depend on a small number of large winners.
- A high win rate is not a sufficient acceptance metric.
- Premature fixed take-profit rules can truncate the right tail that trend systems rely on.
- Repeated false breakouts and clustered losses are expected risks, especially in range-bound markets.
- Pyramiding increases exposure as a trend develops; it must remain within the project's 1x gross exposure cap and risk budget.
- Daily strategy signals executed from 1-minute data require explicit candle-close and next-executable-price semantics.

### 2.4 Source-review checklist for each implementation

- Does the channel exclude the current candle? For a close-confirmed breakout at time t, the threshold must be computed from completed bars strictly before t.
- Is N calculated using the intended Wilder-style smoothing, or a different ATR/SMA approximation?
- Are entry/exit channels shifted correctly?
- Are stops and add-ons evaluated in a deterministic order?
- If a single OHLC bar touches both stop and add-on/exit levels, does the simulator use conservative ordering or finer-grained data?
- Are gaps modeled at the next executable price rather than the theoretical stop price?
- Are fees, spread, slippage, funding, and liquidation included?
- Are long and short rules symmetric in code and in the cost model?

## 3. TSMOM and managed-futures framework

### 3.1 External references

- Framework: https://github.com/engineerinvestor/systematic-trend-following-with-managed-futures
- Academic paper: Moskowitz, Ooi, Pedersen (2012), *Time Series Momentum*, Journal of Financial Economics 104, 228–250. Public PDF: https://fairmodel.econ.yale.edu/ec439/mosk.pdf
- Additional research notebooks: https://github.com/Manojith-Padala/futures-notebooks

The 2012 paper studies time-series momentum across a diversified set of futures markets. Its evidence must not be interpreted as proof that the same signal is profitable on one BTCUSDT perpetual contract.

### 3.2 Source observations recorded during review

The following observations were extracted from the external framework during the research session. Re-fetch the current default branch and record its exact commit before implementation.

**File: `src/tf/signals/momentum.py`**

- Exposes `timeseries_momentum` with lookbacks including 63, 126, and 252 trading days.
- Supports sign-based and continuous-strength transformations.
- Supports a configurable skipped-recent-bars parameter.
- The source comments distinguish the classic paper-style sign signal from a continuous-strength transform.
- The implementation uses a lag to avoid using information unavailable at decision time.

**File: `src/tf/signals/breakout.py`**

- `channel_breakout()` uses a rolling channel that includes the current observation. The source comments characterize it as a channel-position oscillator, not a true breakout trigger.
- `donchian_breakout()` shifts prices before calculating the prior channel, which is the appropriate pattern for a close-confirmed breakout.

This is a useful code-review warning: a function name containing “breakout” does not prove that its threshold excludes the current bar.

**File: `src/tf/signals/moving_average.py`**

- The source distinguishes price-versus-moving-average calculations from fast/slow moving-average comparisons.
- Similar function names can encode materially different signal definitions. Review formulas, not names.

**File: `configs/crypto/mop2012_tsmom.yaml`**

- Uses a long lookback and daily signal cadence.
- The reviewed configuration included a synthetic-data preference with non-strict fallback, zero configured fees, and exposure settings that exceed this project's leverage cap.
- It therefore cannot be copied as an AlphaTradingEngine experiment configuration.

**File: `configs/crypto/tsmom_1_3_12.yaml`**

- Combines shorter and longer momentum horizons.
- It inherits the need to independently validate data provenance, costs, funding, leverage, and execution timing.

### 3.3 Required adaptations for AlphaTradingEngine

Do not copy the external configuration. A project-specific TSMOM experiment must:

1. Require the frozen local BTCUSDT dataset; synthetic fallback must be disabled and missing data must fail closed.
2. Enforce 1x maximum gross exposure.
3. Apply the actual configured trading fee and slippage model.
4. Include historical perpetual funding payments/receipts with correct timestamps and position direction.
5. Specify whether lookbacks are calendar days or trading bars, and how missing candles are handled.
6. Generate a signal only after the relevant higher-timeframe candle closes.
7. Execute on the next modeled available 1-minute price.
8. Compare 12-month-only against 1/3/12-month combinations without selecting parameters on the final test period.
9. Test uptrend, downtrend, and range regimes separately.
10. Compare against buy-and-hold and a matched-exposure random-entry baseline.

### 3.4 Candidate definitions

These are research definitions, not validated trading recommendations.

**TSMOM-12M**

\[
s_t = \operatorname{sign}(P_{t-1}/P_{t-1-L}-1)
\]

where L is a clearly specified 12-month lookback in the chosen data calendar. The signal is evaluated after the relevant bar closes.

**TSMOM-1/3/12M**

Compute the sign of returns over 1-, 3-, and 12-month horizons and combine them using a predeclared weighting scheme. Equal weighting is a reasonable baseline, not an assumed optimum.

The portfolio/risk layer must independently cap position size and exposure. Signal strength must never override the risk engine.

## 4. Cross-cutting backtest failure modes

The following issues must be checked for every strategy, not only Turtle and TSMOM:

1. **Current-bar contamination:** rolling highs/lows include the bar being tested, so a claimed breakout may be impossible or incorrectly delayed.
2. **Look-ahead:** indicators, regime labels, resampling, or normalization use future observations.
3. **Same-close fills:** a signal requiring the final close is filled at that same close without a valid closing-auction model.
4. **Intrabar ambiguity:** OHLC bars do not reveal whether stop, target, and add-on levels were touched first.
5. **Synthetic fallback:** missing real market data silently replaced by synthetic prices.
6. **Unrealistic costs:** zero fees, no spread/slippage, or no funding for perpetual contracts.
7. **Leverage mismatch:** strategy configuration silently exceeds project risk constraints.
8. **Parameter leakage:** repeated tuning on the final evaluation period.
9. **Regime aggregation:** a profitable total result hides large losses in a particular regime or year.
10. **Insufficient trades:** a few large wins are mistaken for robust evidence.

## 5. Candidate strategy inventory

This is a research backlog. Statuses below do not imply porting or successful backtests.

| ID | Candidate | Status at this log | Next review |
|---|---|---|---|
| T01 | Turtle System 1 (20/10 plus original filters) | Research outline; full rule verification pending | Authoritative rules and code parity |
| T02 | Turtle System 2 (55/20) | Research outline; full rule verification pending | Position sizing and execution |
| M01 | TSMOM 12M | External source reviewed | Re-fetch, freeze data, define calendar |
| M02 | TSMOM 1/3/12M | External source reviewed | Weighting and out-of-sample comparison |
| B01 | ADX + EMA pullback | Candidate notes only | Exact source and short-side symmetry |
| B02 | ATR volatility expansion | Candidate notes only | Intrabar breakout and volume timing |
| B03 | Bollinger bandwidth expansion | Candidate notes only | Compression/expansion definitions |
| R01 | Bollinger + RSI mean reversion | Candidate notes only | Range filter and trend-loss controls |
| G01 | Fixed grid | Not yet reviewed in this log | Inventory and trend exit |
| G02 | ATR-adaptive grid | Not yet reviewed in this log | Spacing adaptation and risk cap |
| S01 | Z-score mean reversion | Not yet reviewed in this log | Stationarity and regime dependence |
| S02 | Cointegration / spread trading | Not yet reviewed in this log | Pair stability and hedge-ratio leakage |

Earlier chat research also mentioned Aroon, CMF, MFI, CCI, Fisher Transform, Supertrend, AdxSmas, BbandRsi, and MultiMa. Those are leads only. Their exact source files and implementations must be re-opened and documented before any status upgrade.

## 6. Proposed next research sequence

1. Review fixed-grid and ATR-adaptive-grid repositories, with special attention to inventory exposure, trend runaway, grid reset logic, and liquidation risk.
2. Review Z-score and cointegration implementations, checking stationarity tests, rolling hedge-ratio estimation, and look-ahead leakage.
3. Verify original Turtle rules against an authoritative primary source and map each rule to a deterministic unit test.
4. Freeze the external repository commit SHAs and exact source files for every strategy under consideration.
5. Only after source review, write a strategy-neutral C++ port contract. Do not implement or optimize yet.
6. Run all candidates through the same backtest engine and experiment contract defined in `README.md`.

## 7. Non-claims

At the time this log was written:

- No strategy in this document has been independently backtested in AlphaTradingEngine as part of this research session.
- No profitability claim is made.
- No source-code port is claimed.
- No strategy has passed out-of-sample or stress acceptance.
- No live trading is authorized.

## 8. Retrieval date

Research notes consolidated: 2026-12-28. External repositories are mutable; future AI agents must record the exact commit SHA and retrieval date when rechecking them.
