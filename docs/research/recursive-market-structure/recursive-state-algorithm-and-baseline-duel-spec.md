# Recursive Market-State Algorithm — Integration and Baseline Duel Specification

Status: implementation specification; no existing strategy or baseline is modified by this document.

## 1. Objective

Turn the recursive market-state research into a C++17, pluggable decision overlay and evaluate it against the frozen historical baseline in an isolated strategy duel.

The algorithm is not a replacement for the execution engine, risk manager, or existing strategy family. It supplies a point-in-time market-state estimate and a calibrated confidence/risk modifier to an unchanged signal stream.

## 2. Non-negotiable experiment controls

### Selected baseline candidate: G26 (artifact recovered; replay-parity gate remains)

G26 is selected as the primary candidate from the G20+ experiment family because the recovered historical summary identifies it as the strongest combined long/short result among G24–G27: simultaneous long and short with the 2R/1R exit configuration; reported ending equity 8,608.35 USDT from 10,000 USDT, max drawdown 34.11%, and profit factor 0.9495. The same summary reports 1,143 trades, 3,961.57 USDT fees, and positive rolling OOS folds in 14/30.

The original Actions artifact has now been recovered and pinned:
- Workflow run: [51250303362](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51250303362)
- Artifact: `btcusdt-trailing-threshold-2r-report`, artifact ID `17627517626`
- Artifact ZIP SHA-256: `dec3f1da4bfe7b724f86dbba9d372e27902caa229b3fca0586960b425be742e8`
- Source branch/commit: `research/trailing-threshold-2r` / `d5a67fc3f49dfb09b7616ae04b5a36ca7fb9e6c5`
- The artifact contains the G26 trade ledger and fold ledger, plus the G8–G27 ledgers and the matrix report.
- The source manifest pins 1,598,400 continuous 1m candles from 2023-12-01 00:00 UTC through 2026-12-14 23:59 UTC.
- The tournament uses 6 months of warm-up/training (17,280 M15 bars), then 30 consecutive 30-day OOS folds (86,400 M15 bars). Thus the G26 OOS test interval is approximately 2024-05-29 through 2026-11-15; the final roughly 30 days of the input tape are not part of those 30 OOS folds.
- The source code defines G26 as both long and short trend-breakout signals, with a 2R trailing activation and 1R trail distance, inside the same shared account as the dynamic range-grid sleeve. It is not a trend-only strategy. An important execution detail: the original 2.5R fixed take-profit target remains active at the same time; the trailing stop does not replace it. The default trend stop is 1.5 ATR, the default reward/risk target is 2.5R, and the trend signal is generated on 15m with 1h/4h EMA20/EMA50 direction filters. The trailing stop is calculated from the prior completed 1m bar's maximum favorable excursion, then tested against the current 1m bar, avoiding same-bar MFE look-ahead.
- The workflow's runner fixes initial equity at 10,000 USDT, risk fraction at 1%, gross leverage cap at 1x, taker fee at 5 bps, and slippage at 2 bps. Historical funding events are loaded and charged by the shared 1m execution engine. Important correction from direct call-site audit: although the tournament computes a 400-candidate grid sweep and creates `tunedExecutionConfig`, G26 is invoked with `executionConfig`, not `tunedExecutionConfig`. Therefore G26 does **not** use the selected 400-candidate grid parameters. Its 619 grid trades use the base/default grid configuration. The tuned grid is used by G4/G5, not G26. The grid tournament details are relevant to G4/G5 only and must not be attributed to G26.
- G26 base/default dynamic grid parameters from the source defaults: 48 closed H1 bars for range bounds, ATR14, minimum range height 2.0 ATR; 8 intervals; stop buffer 0.25 ATR; 0.001 quantity per level; minimum net reward/risk 2.5; at least 2 eligible levels. These values are the code defaults unless overridden by the runner; the CLI/workflow override audit remains part of the replay-parity gate.
- The separate 400-candidate tuning sweep (lookback 24/36/48/72/96 H1 bars, minimum height 1.5/2/2.5/3 ATR, stop buffer 0.25/0.5/0.75/1 ATR, intervals 4/6/8/10/12; promotion gate >=30 trades, net positive, PF >1.1, 2/3 profitable segments, DD <15%) is performed for G4/G5 only, not G26.
- The G26 signal-generation path forces `BreakoutOnly`, uses the decision matrix, and clears the sentiment series for this group. The run still generates sentiment data for other matrix groups, but G26 itself does not consume those sentiment observations.

The artifact and source provenance are now pinned, but the baseline is **not yet frozen for the recursive duel**: the ZIP's CSV ledgers still need independent row-level audit and a clean replay-parity check. Do not call a reconstruction the original G26, and do not silently alter its timeframe or execution rules.
- Keep G14's historical short-only +1.97% result as a separate reference, not the primary baseline for this duel.
- Preserve all G0–G27 experiment definitions and historical outputs unchanged.


- Preserve the original baseline strategy implementation, G0–G27, configs, ledgers, and historical reports. Do not edit, delete, rename, or silently reconfigure them.
- Work on branch `feat/recursive-state-duel`; the research branch and PR #33 remain untouched.
- For strict historical G26 parity, use the exact 1m input tape pinned by the recovered artifact: 2023-12-01 through 2026-12-14 UTC (1,598,400 bars), while evaluating the original 30 OOS folds only (approximately 2024-05-29 through 2026-11-15). Do not substitute the separate 1,578,240-bar tape ending 2026-11-30.
- Initial equity: 10,000 USDT; risk budget: 1% per trade; maximum gross leverage: 1x; taker fee: 5 bps; slippage: 2 bps; include funding cashflows.
- Historical G26 parity uses its original 15m trend-signal close and 1m execution path; the strategy backtest documents next-open fills. Do not change G26 to a 5m signal in the primary A/B duel. Any separately standardized 5m-close/next-1m experiment must receive a distinct experiment ID and must not be reported as historical G26.
- All arms use the same execution simulator, position sizing, funding schedule, stop/target rules, and portfolio constraints. A missing or invalid feature must never improve a model's score by silently dropping the corresponding baseline period.
- Main evaluation is chronological walk-forward. Every label must be fully mature before it enters training. Model selection and calibration happen only inside the training window; test periods remain untouched.
- No live order submission. Offline backtest and simulation only.

### Baseline pin

The historical reference result recorded for the baseline run is: +1.97% total return, 15.40% max drawdown, PF 1.012, 312 trades, 31.73% win rate, and approximately 1,999.53 USDT fees. Its recorded setup was a short-only TrendPullbackBreakout variant using 4h+1h trend, 15m signal and 1m execution, EMA20/50, ATR14, structural/1.5ATR stop and 2.5R target. The run configuration recorded 10,000 USDT, 1% risk, 1x max leverage, 5bps taker fee and 2bps slippage.

Before running the duel, the exact baseline commit, config, data checksum, funding file checksum, and trade-ledger checksum must be pinned from the authoritative baseline artifact. The current source tree contains a TrendPullbackBreakout implementation that can emit both long and short signals and has a default 2.0R target; do not assume that source default is identical to the historical short-only benchmark. If the exact historical artifact cannot be recovered, report the mismatch and create a separately named reproducible baseline run; never relabel it as the historical baseline.

## 3. Algorithm layers

### Layer 0 — Point-in-time feature frame

At each baseline decision timestamp (the original G26 trend decision is on a closed 15m bar), build an immutable `MarketFeatureFrame` from only completed bars and externally available observations:

- 15m, 1h, 4h, 1d price states.
- Per-timeframe EMA20/EMA50 direction, normalized EMA distance, ATR-normalized displacement, and state age.
- Previous 4h state and bounded recent 4h state history.
- Realized volatility and absolute trailing return.
- Optional behavior frame: account/position ratio gap G, OI change, taker buy/sell pressure, and validated availability metadata.

Every feature carries `observation_at`, `window_start`, `window_end`, `available_at`, source/version ID, semantic rule ID, and validation status. Feature values with unknown or future `available_at` are unavailable to the strict backtest.

### Layer 1 — Recursive multiscale state encoder

Represent each completed timeframe as one of `UP`, `DOWN`, `RANGE`, or `UNKNOWN`. Do not use a future candle to finalize a state.

The initial compact state key uses:
- current 4h state (parent state),
- current 1d state (slow context),
- previous 4h state (path memory),
- 4h state age bucket,
- volatility bucket.

15m and 1h states are retained as candidate context features, but are not automatically forced into the state key: Round 27 found path-memory LogLoss gains in 2025 and 2026, while incremental gains from simply adding all smaller-scale current states were mixed. Round 28 suggested 4h previous-state memory carried more incremental information than 15m memory. Ablation must decide whether 15m/1h features add out-of-sample value.

### Layer 2 — Adaptive-memory transition estimator

Implement a hierarchical variable-order categorical transition model in C++17:

1. Candidate history depths: 1, 2, 3, 6, and 12 completed 4h states.
2. Maintain transition counts for each context and next 4h state.
3. Apply Dirichlet/Laplace smoothing; never return a zero probability.
4. Back off from the longest context to shorter contexts when support is below a minimum count.
5. Select the effective history depth using prequential/expanding-window LogLoss on training data only. Prefer the shortest context within one standard error of the best validation score.
6. Output calibrated probabilities for the next 24h 4h-regime label (UP/DOWN/RANGE), the selected history depth, support count, entropy, and a confidence/uncertainty score.
7. If state support is inadequate or the model is out of calibration, return `UNKNOWN` and let the baseline signal pass unchanged.

This is a practical variable-memory state-transition estimator, not a claim that the market is a true finite-order Markov chain and not yet a Bellman-optimal policy.

### Layer 3 — Signal overlay (no independent directional invention)

The overlay receives the unchanged baseline candidate signal:

- If the recursive model is `UNKNOWN`, preserve the baseline signal unchanged.
- If the model is sufficiently calibrated, estimate whether the next-24h state distribution conflicts with the candidate direction.
- Use training-only calibrated thresholds to either (a) preserve the signal, (b) reduce risk budget, or (c) veto a signal only when the estimated adverse-state probability exceeds the pre-registered threshold.
- The overlay cannot reverse a long into a short or create a trade where the baseline produced none.
- Risk multiplier is bounded to [0, 1]; it cannot increase baseline risk or leverage.
- All vetoes and risk reductions must be logged with model version, feature timestamp, probability vector, chosen memory depth, calibration version, and reason.

### Layer 4 — Optional behavioral structure overlay

Construct the research gap as:

`G = log(R_position) - 0.5 * (log(R_global_account) + log(R_top_account))`

G measures relative position/account ratio composition; it is not absolute exposure, trader identity, or a direct buy/sell signal.

Candidate behavioral inputs:
- G level, change, and robust rolling z-score.
- OI level/change, separately timestamped.
- Taker buy/sell pressure, with object-version-specific window semantics.
- Price-state transition type and time since confirmation.

Hard data gates:
- Round 61 mappings for the three account/position ratio fields are candidate mappings, not fully REST-reconciled.
- Round 60 explicitly leaves earliest API availability unresolved.
- Round 50/56 show archive object-version-dependent taker timestamp semantics and historical republication.
- Rounds 57/58 support current-version BTCUSDT OI valuation-time alignment, but do not prove earliest API availability.
- Rounds 71/72 use 72 selected dates, not a continuous three-year feature panel.

Therefore **the behavior overlay must be disabled in the primary strict three-year duel until a continuous, point-in-time, versioned feature panel is built and validated**. It may run as a separately labeled exploratory matched-date study, never as the headline full-period backtest. No missing feature may be backfilled from a later archive version.

### Layer 5 — Optional psychology latent-state research

Do not hardcode labels such as fear, greed, FOMO, or panic from OHLC or ratio gap. A psychology state can be added only when directly observable, validated proxies (e.g. attention/social activity) and a point-in-time availability contract exist. Until then it remains a research hypothesis, not a live model input.

## 4. Strategy duel arms

The primary duel is G26-specific. The wider G0–G27 matrix remains preserved for later cross-baseline replication; do not imply that one G26 result validates the overlay across every group.

| Arm | Signal source | Added model | Purpose |
|---|---|---|---|
| A — Frozen G26 | Exact historical G26, after provenance/parity gate | None | Control |
| B — G26 + recursive state | Same unchanged G26 signal | Multiscale state + adaptive path memory | Test whether path/state information improves decisions |
| C — G26 + recursive + behavior | Same unchanged G26 signal | B + strictly point-in-time behavioral structure | Test incremental value of crowd/position structure |

For the primary full three-year comparison, C is identical to B until the behavior panel passes data gates. The exploratory C matched-date test must report A and B on exactly the same matched timestamps and cannot be compared directly with full-period A/B results.

No G0–G14 member is edited or replaced. The overlay is a new independent module and new experiment ID.

## 5. Evaluation and acceptance

Report for each arm and each calendar year/quarter/month:
- net return after fees, slippage and funding;
- max drawdown, profit factor, win rate, trade count;
- gross PnL, fees, slippage, funding, net PnL;
- exposure time, average leverage, turnover;
- long/short breakdown and regime/transition-type breakdown;
- veto count, risk-reduction count, feature availability coverage;
- calibration (LogLoss, Brier score, reliability bins), and model coverage;
- full trade ledger and matched timestamp comparisons.

Primary acceptance is not “highest total return.” B/C must improve out-of-sample risk-adjusted results without unacceptable drawdown, retain performance across multiple years/regimes, and show incremental value over A on identical periods. Use paired block/date bootstrap confidence intervals. Report all failed and neutral experiments.

A strategy cannot pass if improvement comes only from fewer trades, one exceptional quarter, an unverified feature, a revised baseline, or a look-ahead timestamp.

## 6. Implementation sequence

1. Recover and pin the exact G26 artifact/config/ledger (artifact and source provenance now pinned); independently audit CSV rows, funding/data checksums, and establish clean replay parity before freezing A.
2. Add pure C++17 feature/state structures and unit tests; no execution integration yet.
3. Add the adaptive-memory transition estimator and prequential calibration tests.
4. Add a signal-overlay adapter that cannot change side or increase risk.
5. Add A/B/C experiment runner using one shared event/execution simulator.
6. Run baseline reproduction first; require metric and ledger parity before B.
7. Run B on the full three-year tape with strict walk-forward splits.
8. Build the full versioned behavior panel; only then enable C for strict full-period evaluation.
9. Publish experiment manifest, checksums, code commit, logs, monthly reports, and complete trade ledgers.

## 7. Explicit non-goals

- No live trading or order submission.
- No Python strategy implementation; the runtime algorithm and overlay are C++17.
- No changes to existing baseline/G0–G14 code.
- No leverage increase, no martingale, no averaging down, no risk budget above baseline.
- No causal or psychological claim from observational matched studies.
- No dynamic programming policy until transition probabilities and state sufficiency are independently validated.


## Integration audit update — 2026-12-24
A source-path audit of the actual G26 shared-account runner found the exact overlay insertion boundary and two prerequisites that must be completed before a valid A/B run:

1. The trend decision path is `RegimeStrategyBacktest::run` -> `SharedRegimeGridPortfolioBacktest::runPrepared` -> `SharedPortfolioStrategyAdapter::build` -> `SharedTrendGridPortfolioExecution::run`. The adapter converts each valid M15 trend signal into a next-1m-open order and computes requested quantity from `initialEquity * maxRiskFraction * signal.riskMultiplier / stopDistance`. Therefore the overlay must modify only the trend signal risk multiplier (or veto that trend entry) before adapter conversion. It must not alter grid orders, stop/target geometry, or baseline side. This is the clean A/B insertion seam.
2. Current offline runner materializes M1/M15/H1/H4 series; it does not currently materialize a 1D candle series. The recursive feature encoder requires M15/H1/H4/1D input. A causal 1D aggregation step from the already-loaded local 1m tape (or a checksum-pinned local 1d cache with validation) is required; silently substituting H4 for 1D is forbidden.
3. There is not yet a training-sample builder connecting completed 4H regime histories to matured forward 4H labels. The builder must stamp `labelAvailableAtMs` at the actual completed target 4H candle close, enforce `labelAvailableAtMs <= foldTrainingCutoff`, and fit a fresh model per chronological training window. Validation must be prequential and use only labels mature at each decision timestamp.
4. Overlay thresholds and reduced-risk multiplier must be calibrated only on each fold's training window, frozen for that fold's OOS segment, and compared against A with identical signals/execution/costs. If training support is insufficient, B must fall back to A unchanged and record the fallback count.

Until these are implemented and tested, the current recursive module is a research component, not an integrated strategy. No A/B profitability claim is valid yet.


## UTC D1 aggregation implementation — 2026-12-24
Added `research::DailyCandleAggregator` in `include/research/DailyCandleAggregator.h`. It aggregates only complete UTC days from the local 1m tape, validates minute alignment and exact one-minute continuity, ignores partial edge days, and rejects gaps/duplicates or incomplete interior UTC days. This prevents a partial D1 candle from being exposed as a completed higher-timeframe state. Tests cover two complete days, partial first/last days, and an interior missing-minute rejection. CI target: `daily_candle_aggregator_tests`.

This is only the D1 data-preparation primitive. It is not yet wired into `OfflineBtcusdtBacktestRunner` or the recursive feature encoder's fold lifecycle; no A/B backtest has been run. The next integration step is to call this aggregator immediately after loading and validating M1, then pass the resulting D1 series into each fold-local encoder fit. The encoder must still enforce decision-time visibility and training-cutoff-only volatility quantiles.
