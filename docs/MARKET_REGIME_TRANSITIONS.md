# Adaptive Market Regime and Strategy Routing

## Scope
BTCUSDT only. C++17. PAPER only. The first production-shaped regime model uses three market states: Uptrend, Downtrend and Range. Unknown is a fail-closed operational state, not a fourth market regime.

## Timeframes
- 4h: broad directional context and trend filter.
- 1h: primary regime classification; only closed candles update the state machine.
- 15m: entry timing, never allowed to override the 1h regime by itself.

## Regime-to-strategy mapping
- Uptrend -> trend-long strategy (pullback first, breakout as secondary setup).
- Downtrend -> trend-short strategy (rally rejection first, breakdown as secondary setup).
- Range -> dedicated range strategy planned; until implemented, PAPER opens no new entries in Range. Existing positions remain under protective stop/target management.
- Unknown / Transition -> no new entries. Regime changes require two consecutive closed 1h candles and the safe handoff gate.

The classifier uses EMA alignment and slope, price path efficiency / structure, and ATR-normalized movement. The PAPER session now evaluates the router on each newly closed 1h candle, with 4h context, and gates entries to the confirmed directional regime. The first implementation is deterministic and interpretable. Its scores are research heuristics, not calibrated probabilities or validated thresholds. ADX/Bollinger features and walk-forward calibration remain follow-up work.

## Sentiment
A separate 0-100 fear/greed input is modeled independently from price regime. Bands use inclusive integer ranges: 0-19 extreme fear, 20-39 fear, 40-59 neutral, 60-79 greed, 80-100 extreme greed. The risk multiplier is now an input to the position-sizing calculation. A fresh observation can be supplied to PaperTradingSession; absent, stale or invalid observations use multiplier 1.0. The production market-data loop does not yet fetch a sentiment feed, so live sentiment-driven scaling is not active until a verified adapter is connected.

- Extreme fear (0-19): suggested risk multiplier 0.65. It is not a buy signal and must never trigger an automatic long or reverse a short.
- Fear (20-39): suggested risk multiplier 0.85.
- Neutral (40-59): suggested risk multiplier 1.00.
- Greed (60-79): suggested risk multiplier 0.90.
- Extreme greed (80-100): suggested risk multiplier 0.65.

When extreme fear occurs during a Downtrend, the system remains on the short regime and does not open a countertrend long merely because sentiment is low. A long strategy may become eligible only after the normal price-regime process confirms Uptrend on two consecutive closed 1h candles; the ordinary strategy handoff, order reconciliation and flat-position requirements still apply. Sentiment does not bypass these gates. This is a conservative confirmation rule, not a claim that a bottom has been identified.

Missing, future-dated or stale sentiment is unavailable; the router falls back to neutral risk scaling rather than fabricating a value. A fresh sentiment observation is required before sentiment-based risk reduction can be applied. A production adapter for the selected Binance sentiment source is not yet wired; no source is fabricated.

## Multidimensional strategy decision matrix

The shared `MarketDecisionMatrix` is used by both PAPER routing and historical regime backtests. It evaluates four axes: confirmed regime (up/down/range), trend strength (weak/moderate/strong), ATR-percent volatility (low/normal/high), and sentiment band (five valid fear/greed bands; unavailable data uses neutral risk scaling).

| Regime | Trend strength | Volatility | Selected setup | Structural risk |
|---|---|---|---|---:|
| Up / Down | Strong | High | Breakout continuation | 0.65x |
| Up / Down | Strong | Low / Normal | Pullback continuation | 1.00x |
| Up / Down | Moderate | Low / Normal | Pullback continuation | 0.85x |
| Up / Down | Weak | Low / Normal | Pullback continuation | 0.70x |
| Up / Down | Weak | High | No trade | 0x |
| Range | Any | Low | Mean reversion | 0.85x |
| Range | Any | Normal | Mean reversion | 1.00x |
| Range | Any | High | No trade | 0x |
| Unknown | Any | Any | No trade | 0x |

Sentiment risk multiplier is then multiplied by structural risk and capped at 1.0. Sentiment is never a directional signal. A stale/missing sentiment observation uses 1.0 (neutral) rather than inventing a value. The current historical backtest has no timestamped sentiment series input, so historical matrix replay uses the unavailable/neutral fallback; sentiment-specific performance is not yet OOS-validated. Default ATR-percent bands are low below 0.25%, normal from 0.25% to below 0.80%, and high at or above 0.80%. Trend strength uses the classifier's path-efficiency and long-EMA-slope features. These are explicit initial heuristics, not calibrated probabilities; thresholds must be assessed in walk-forward OOS before any claim of edge.

The matrix selects distinct pullback-only and breakout-only trend entry modes in addition to range mean reversion. The same matrix decision also scales per-trade risk in historical portfolio simulation. No new strategy family or ML model is introduced.

## State confirmation and handoff
- Two consecutive closed 1h candles confirm a regime transition by default.
- Hysteresis and cooldown prevent rapid flipping.
- All six pairwise transitions among Uptrend, Downtrend and Range are supported.
- On transition, old strategy loses permission to add exposure but may protect/manage existing exposure.
- Reconcile orders and protect existing position before handoff; this initial safe handoff waits for flat before activating the new strategy.
- Risk halt overrides every strategy.
- This is a conservative sequential handoff. Concurrent hedge-mode long/short position accounting is not implemented by this router and must not be represented as available.

## Account and execution constraints
- PAPER initial equity for a fresh account: 10,000 USDT.
- Risk per trade: 1% of current equity (initially 100 USDT).
- Maximum gross notional leverage: 1x.
- Target gross RR: 2.5.
- Fees and modeled slippage are applied by the existing paper execution/sizing components. Funding cost and full net-RR acceptance still require integration and validation.
- Existing saved PAPER checkpoints are not silently reset. If an old 100 USDT checkpoint exists, it will be restored as-is; archive/reset it deliberately before starting a new 10,000 USDT simulation.

## Validation status
Regime routing and sentiment-adjusted risk sizing are now connected to the PAPER entry path. Range entries remain deliberately disabled pending a dedicated range signal generator. The latest commits still require a fresh CI run before this integration is considered validated. No profitability claim is made.


Controlled validation: the offline runner executes matrix-enabled and matrix-disabled variants over identical BTCUSDT candles, funding events, regime classifier, state machine, execution costs, and portfolio constraints. The disabled baseline uses the combined trend entry mode with unscaled risk; the matrix variant selects pullback/breakout/range setups and applies structural risk multipliers. Both variants are also evaluated with the same rolling walk-forward procedure. Historical sentiment remains neutral because no timestamped sentiment archive is supplied.


## Backtest performance note

The historical regime replay now passes closed higher-timeframe candle indices directly to the classifier. It no longer constructs and copies growing 1h/4h KlineSeries prefixes at every hourly update. Indexed extraction is covered by equivalence tests against copied prefixes. This removes prefix allocation/copy overhead; the EMA calculations still scan the visible history and remain a separate optimization target. No strategy, signal, risk, or execution rule is changed.


## EMA precomputation

The regime classifier can prepare fast, slow, and long EMA series plus the long-EMA slope series in one linear pass per timeframe. Historical strategy replay builds these caches once for the 1h and 4h inputs and uses indexed lookups during replay. ATR and structure features remain calculated over their bounded lookback windows at each hourly update. Cache-equivalence tests compare cached outputs against the original uncached indexed calculations. This changes computation strategy only; it does not change classifier formulas or trading rules.


## Reproducible historical sentiment index (initial implementation)

The repository now contains a C++17 BTC-specific sentiment index and a deterministic data-preparation script. It is an independently designed research indicator, not Binance's proprietary Fear & Greed formula.

Daily factors are: combined 30d/90d momentum percentile (25%), inverse 30d drawdown percentile (25%), inverse downside-deviation percentile (20%), taker-buy-volume-ratio percentile (15%), and funding-rate percentile (15%). Percentiles are calculated against prior observations only, with a 90-observation minimum and a maximum 365-observation lookback. The current observation is never inserted into its own reference distribution. The data preparation script uses Binance UM 1m archives, computes UTC-daily factors from closed candles, and refuses missing funding days rather than imputing them.

The output timestamp is the UTC day close. Consumers must make the value available only from the following UTC day; this one-day availability shift is an integration requirement, not performed by the factor generator. Missing/invalid factors fail closed in the initial all-factors-required implementation. The timestamped series is now loaded by the offline BTCUSDT backtest runner and passed through the regime strategy replay and walk-forward configuration. At each 15m close, the replay advances only through observations whose UTC day-close timestamp has passed; the existing 36-hour freshness check then controls whether the risk multiplier is valid. The matrix-disabled baseline receives the same series but does not use it. PAPER sizing is not yet connected. The factor weights and feature windows remain hypotheses requiring OOS evidence before PAPER use.


The matrix validation workflow now regenerates `daily_sentiment_factors.csv` from the repository's raw 1m archives and normalized funding events immediately before replay. This avoids relying on a manually maintained or stale factor file. The workflow must complete successfully before any sentiment-inclusive A/B result is accepted.

The factor preparation excludes trailing UTC days newer than the latest archived funding observation (the current partial month). Missing funding on any earlier day is still a hard failure; no factor values are imputed.

The 30d downside-deviation factor is the root mean square of negative daily returns over the full 30-day window, with non-negative days contributing zero; it is not the standard deviation conditional only on down days.

The offline runner's sentiment CSV reader validates the exact schema and normalizes CRLF line endings before parsing.


## Per-trade decision audit

Each offline trade-ledger row now carries the decision context from the signal candle that caused the next-open entry: classifier EMA values and long-EMA slope, ADX proxy, normalized ATR, path efficiency and structure direction; sentiment score/availability/band; matrix enablement, trend-strength and volatility bands, selected matrix setup and reason; plus the original stop, target and realized entry-to-stop reward/risk. These are signal-time values, not values recalculated at the eventual fill or exit. The entry still executes at the following candle open, and the initial RR is recomputed against that actual slipped fill. Missing sentiment remains explicitly unavailable rather than being represented as a real neutral observation.

Use these fields to isolate whether losses came from regime classification, matrix selection, strategy trigger quality, or stop/target geometry. They do not by themselves prove that a setup is profitable; evaluate each subgroup on chronological OOS data after checking sample size and execution costs.


### Strategy-native entry diagnostics

The trade ledger also records the values computed by the selected strategy on the signal candle. Trend entries include the 15m pullback EMA and ATR, 1h/4h fast and slow EMA pairs, prior breakout high/low, recent swing high/low, pullback detection, breakout confirmation/distance, and stop/target distance in ATR units. Range entries include RSI, Bollinger lower/middle/upper bands, prior bands used for the re-entry test, re-entry flag, swing boundaries, and stop/target distance in ATR units. The signal close is recorded separately from the actual next-open fill.

The ledger includes the sentiment observation timestamp as well as availability. A displayed fallback score of 50 with `sentiment_available=0` means unavailable, not neutral. Strategy-specific fields that do not apply to a trade are zero/false and must be interpreted together with the `setup` column.

Regression tests assert that trend and range signals populate their strategy-native diagnostics. These are descriptive audit fields; they do not change entry, exit, sizing, or matrix rules.


Audit diagnostics validation trigger: `[run-matrix-backtest]` reruns the full offline BTCUSDT three-group and walk-forward comparison with the expanded ledger schema.


## Trade-ledger review: first diagnostic findings

The latest expanded ledger was checked for CSV shape, signal/entry timestamps and strategy-native fields. The three original ledgers contain 691 / 1,070 / 1,070 rows and 63 columns each. All 902 available sentiment observations in the matrix+sentiment ledger were timestamped no later than the corresponding entry; unavailable observations remain explicitly marked unavailable.

The matrix+sentiment ledger shows a large difference between pullback entries that do and do not also close beyond the prior swing boundary. In uptrend, 437 unconfirmed pullback entries lost about 4,541 USDT in aggregate, while 40 entries that also closed beyond the prior high gained about 627 USDT. In downtrend, 350 unconfirmed entries lost about 703 USDT, while 32 entries that also closed below the prior low gained about 814 USDT. This is an observational split, not proof of causality: the breakout flag is an additional signal-candle condition, not a required condition in the existing PullbackOnly entry mode.

The range setup also remains weak: 90 trades lost about 943 USDT net. Sixty of these exited at stop loss and thirteen at take profit; stop-loss exits were generally fast. This suggests the range entry/stop geometry and regime persistence deserve a separate review rather than simply widening stops.

### Isolated pullback-confirmation ablation

A fourth, research-only comparison group has been added without changing the default matrix behavior. It keeps the same market data, matrix, sentiment series, fees, slippage, funding and risk constraints, but requires a pullback signal to also close beyond the prior swing high/low. It exports a separate trade ledger and receives its own walk-forward OOS evaluation. The flag is disabled by default; this ablation is not eligible for PAPER promotion unless it improves net OOS results without unacceptable drawdown and cost sensitivity. The existing three-group results remain unchanged and directly comparable.


## Downtrend breakout ledger audit and isolated ablation

The group-4 confirmed-pullback ledger was inspected at trade level. The Downtrend + TrendBreakout + Short subset contains 84 trades: net PnL -1,401.12 USDT, gross PnL -1,222.49 USDT, fees 193.04 USDT, funding +14.41 USDT, and 16 take-profits versus 68 stop-losses. The average net PnL is -16.68 USDT per trade. This points to weak entry/continuation quality rather than funding or fees as the primary loss source.

All 84 trades were classified as strong trend / high volatility, and the 1h and 4h fast EMAs were both below their slow EMAs. Those features therefore do not discriminate winners from losers inside this selected subset. RSI is zero for all trend-strategy rows because RSI is a range-strategy-only audit field; it must not be interpreted as a measured RSI value for trend trades.

Breakout-distance bins are descriptive only: 20 trades at <=0.1 ATR lost 300.52 USDT; 13 at 0.1-0.25 ATR lost 373.99; 19 at 0.25-0.5 ATR lost 131.29; 24 at 0.5-1 ATR lost 616.81; and 8 above 1 ATR made 21.49. The final bin is too small to justify a threshold. No distance filter is adopted from this result.

A new research-only group-5 ablation is added: preserve the same matrix, sentiment series, candles, funding, costs, sizing and walk-forward procedure, but suppress only Downtrend breakout entries. It is an experiment, not a production rule. The full-history and rolling OOS results must be compared with group 4 and the original baseline. Do not promote the filter unless OOS results improve without relying on a small number of trades.


### Group-5 result: suppress Downtrend breakout (same base as group 4)

The first run exposed a comparison-control error: group 5 had inherited the ordinary matrix+sentiment configuration instead of group 4's confirmed-pullback setting. That run is invalid for the intended one-factor comparison and must not be used. The runner was corrected so group 5 now starts from `confirmedPullbackConfig`, then changes only `disableDowntrendBreakout=true`. The corrected commit passed C++ CI and the offline backtest / walk-forward workflow.

Corrected full-history results:
- Group 4: final equity 5,874.58 USDT, return -41.2542%, max drawdown 46.7374%, 698 trades, fees 3,818.09 USDT.
- Group 5: final equity 6,900.66 USDT, return -30.9934%, max drawdown 37.6049%, 634 trades, fees 4,118.66 USDT.
- Group 5 improves full-history net PnL by about 1,026 USDT and reduces drawdown by 9.13 percentage points versus group 4, while removing 64 trades. Fees are higher because the equity path and position sizes change; fewer trades do not guarantee lower aggregate fees.

Corrected 30-fold rolling walk-forward results:
- Group 4: final equity 7,165.57 USDT, return -28.3443%, max fold drawdown 9.80498%, 518 trades.
- Group 5: final equity 8,228.12 USDT, return -17.7188%, max fold drawdown 9.88690%, 468 trades.
- OOS return improves by about 10.63 percentage points. Maximum fold drawdown is marginally worse by 0.08 percentage points, so risk improvement is not uniform across every metric.

Group 5 remains unprofitable both in-sample and OOS. It is the strongest tested variant so far, not a validated profitable strategy and not approved for PAPER promotion. The remaining dominant loss clusters are Uptrend pullback and Range mean reversion; the Downtrend pullback and Uptrend breakout branches were positive in this corrected group-5 ledger. Continue with one isolated module at a time, preserving group 5 as the current benchmark.


## Group-5 ledger review: Uptrend pullback loss cluster

The corrected group-5 ledger contains 262 Uptrend / TrendPullback / Long trades with net PnL -2,498.96 USDT (gross -504.74, fees 1,800.83, funding -193.40; win rate 29.0%). The corresponding Downtrend / TrendPullback / Short branch has 238 trades and net PnL +418.28 USDT (gross +1,706.32, fees 1,397.20, funding +109.16; win rate 33.2%). Both branches use the same pullback-plus-prior-range-break confirmation. This is a material direction/regime asymmetry, not proof of a universal long-side defect.

Within Uptrend pullbacks, 172 stop-loss exits lost 11,310.8 USDT, while 71 take-profit exits made 9,038.4 USDT; 19 regime-transition exits lost 226.6 USDT. Trend-strength buckets were weak 23 trades / +605.92 USDT, moderate 162 / -2,246.97, strong 77 / -857.91. These subgroup results are descriptive and need OOS validation; do not tune a strength threshold from these full-history splits.

Group 6 is added as a single-factor research ablation from group 5: suppress only Uptrend pullback entries, leaving Downtrend pullbacks, Uptrend breakouts, Range entries, matrix, sentiment, costs and risk unchanged. The implementation is research-only and is evaluated on the same full-history and 30-fold walk-forward process. No strategy promotion is implied.


### Group-6 result: suppress Uptrend pullback

Group 6 was run from group 5 with only Uptrend pullback entries disabled. Both C++ CI and the offline backtest / 30-fold walk-forward workflow passed.

- Full history: final equity 8,934.08 USDT, net return -10.6592%, max drawdown 22.9998%, 392 trades, fees 2,692.57 USDT, funding +39.10 USDT.
- 30-fold rolling OOS: final equity 9,149.50 USDT, net return -8.5050%, max fold drawdown 5.98186%, 311 trades, fees 2,280.40 USDT, funding +73.54 USDT.
- Versus group 5, full-history return improves by 20.33 percentage points and OOS return by 9.21 points; maximum fold drawdown improves from 9.8869% to 5.98186%.

The group-6 ledger still loses 1,065.92 USDT. The remaining largest loss is Range mean reversion: 90 trades, -1,453.49 USDT; Uptrend breakout is close to flat (64 trades, -67.13 USDT); Downtrend pullback is positive (238 trades, +454.69 USDT). This motivates group 7, a one-factor test that suppresses only Range mean-reversion entries from group 6. Group 6 is the current best benchmark, but remains unprofitable and is not approved for PAPER promotion.


### Group-7 result: suppress Range mean reversion

Group 7 starts from group 6 and suppresses only Range mean-reversion entries. C++ CI and the offline backtest / 30-fold walk-forward workflow passed.

- Full history: final equity 10,395.86 USDT, net return +3.95856%, max drawdown 13.2961%, 302 trades, fees 1,963.43 USDT, funding +51.65 USDT.
- 30-fold rolling OOS: final equity 10,153.20 USDT, net return +1.53151%, max fold drawdown 5.98186%, 222 trades, fees 1,445.53 USDT, funding +78.55 USDT.
- The group-7 ledger has 302 trades, net PnL +395.86 USDT, gross PnL +2,307.64 USDT, fees 1,963.43 USDT, funding +51.65 USDT, win rate 33.11%, and profit factor 1.03.
- Remaining branches: Downtrend pullback 238 trades / +481.88 USDT; Uptrend breakout 64 trades / -86.02 USDT.

This is the first positive result in both full-history and rolling OOS tests, but the edge is thin: net profit factor is only 1.03 and fees consume most gross PnL. It is not yet robustly validated. Keep group 7 as a research candidate only; do not promote to PAPER until cost stress, trade-order robustness, and independent validation pass.


## Execution-cost sensitivity for group 7

Because group 7's gross-to-net conversion is dominated by fees and slippage, the runner now applies two isolated cost stresses to the exact group-7 routing/signal configuration: 1.5x taker fees and slippage, and 2.0x taker fees and slippage. Historical funding events and funding rates remain unchanged. Each stress is reported for full history and the same 30-fold rolling OOS procedure. These are robustness checks, not parameter optimization.


### Cost-stress result: group 7 fails robustness

The cost-stress workflow passed, with unchanged signals and trade count for the full-history replays (302 trades in each case). Taker fee and slippage assumptions were scaled together; historical funding remained unchanged.

- Base costs: full-history +3.95856%; 30-fold OOS +1.53151%.
- 1.5x fees and slippage: full-history -9.25855%; OOS -7.24631%.
- 2.0x fees and slippage: full-history -19.6351%; OOS -12.7996%.

The edge disappears under a 50% increase in modeled execution costs. This is a decisive robustness failure: group 7 is not ready for PAPER, even though its base-cost full-history and OOS returns are slightly positive. The next work should improve gross signal quality and net expectancy, not simply tune the cost assumptions. No parameter optimization or promotion is justified from these runs.


## Group-10 hypothesis: unavailable sentiment during Downtrend pullbacks

The group-7 ledger's Downtrend pullback branch contains 27 trades with unavailable sentiment and net PnL approximately -975 USDT. This is a disproportionate loss cluster, but the sample is small and may be regime/time-clustered. Group 10 therefore tests one conservative gate only: require a valid, signal-time sentiment observation before opening a Downtrend pullback. It starts from group 7; every other strategy gate, signal, cost and risk setting remains unchanged. The same full-history and 30-fold OOS procedures are applied. This does not reinterpret unavailable sentiment as a bearish or bullish value.


### Group-10 result: require valid sentiment for Downtrend pullbacks

Group 10 passed C++ CI and the offline backtest / 30-fold walk-forward workflow.

- Full history: final equity 11,523.00 USDT, net return +15.2301%, max drawdown 13.2961%, 275 trades, fees 1,969.86 USDT, funding +34.88 USDT.
- Full-history ledger: net PnL +1,523.01 USDT, gross PnL +3,458.00 USDT, win rate 34.91%, profit factor 1.12.
- 30-fold rolling OOS: final equity 10,153.20 USDT, net return +1.53151%, max fold drawdown 5.98186%, 222 trades. This is identical to group 7's OOS result; the filter did not improve the rolling test result.

The large full-history improvement is therefore not validated out of sample. The 27 removed unavailable-sentiment Downtrend pullback trades were a historical loss cluster, but the OOS folds show no measurable benefit. Do not treat group 10's +15.23% full-history return as evidence of a durable edge. It also has not passed cost stress; group 7's 1.5x cost stress already showed the base edge is highly cost-sensitive. Group 10 remains research-only and is not approved for PAPER.


## Group-11 hypothesis: avoid short pullbacks during Greed sentiment

A group-10 ledger audit isolated 211 Downtrend / TrendPullback / Short trades with valid sentiment observations. The 29 trades in the Greed band produced -1,515.33 USDT net; the single ExtremeGreed trade lost 23.78 USDT. Fear and Neutral bands were profitable in aggregate. These are exploratory descriptive splits, not proof of a predictive relationship.

Group 11 starts from group 7 and changes one condition only: suppress Downtrend pullback entries when the current, valid sentiment band is Greed or ExtremeGreed (sentiment score >= 60). Unavailable sentiment is not reclassified; the group-7 behavior for unavailable observations is unchanged. All other routing, position sizing, execution costs, funding, and risk settings remain unchanged. Evaluate on full history and the same 30-fold rolling OOS process.


Group 12/13 validation command is intentionally tied to the offline historical runner and will execute from repository-local archives; it does not download data during the test.


### Group-11 cost-stress result

Both Group-11 cost-stress replays and their 30-fold OOS runs passed.

| Cost scenario | Full-history net return | 30-fold OOS net return |
|---|---:|---:|
| Base costs | +15.1922% | +15.1593% |
| 1.5x taker fee + slippage | +1.07831% | +4.77152% |
| 2.0x taker fee + slippage | -9.97146% | -7.68098% |

Trade counts are unchanged within each replay (277 full-history, 209 OOS), confirming the cost changes did not alter signal routing. At 1.5x costs, the strategy retains only a thin full-history margin; at 2x it loses. The improvement over Group 7 is meaningful, but cost robustness is not yet strong enough for PAPER.

The full-history calendar-year ledger is uneven: Group 11 net PnL was approximately -173 USDT in 2023 (only 3 trades), +449 USDT in 2024, +162 USDT in 2025, and +1,081 USDT in 2026. A material share of profit is concentrated in 2026, so the aggregate OOS result must not be interpreted as uniform performance across market conditions. Next isolate fee-only and slippage-only sensitivity at 1.5x to identify the dominant execution-cost exposure.


## Group-14 / Group-15 cost decomposition

To identify which execution assumption dominates Group 11's cost sensitivity, the offline runner adds two isolated 1.5x tests: Group 14 increases taker fees only; Group 15 increases slippage only. All signal rules, risk limits, market data and historical funding are held constant. Both full-history and 30-fold rolling OOS metrics are reported. These tests are diagnostic only and do not change the candidate strategy.


### Group-14 / Group-15 result: fees dominate slippage sensitivity

The cost-decomposition workflow passed C++ CI and offline full-history / 30-fold OOS validation. Both tests retain the exact Group-11 trade count (277 full-history; 209 OOS).

| Scenario | Full-history net return | 30-fold OOS net return |
|---|---:|---:|
| Group 11 base costs | +15.1922% | +15.1593% |
| 1.5x taker fees only (Group 14) | +4.7931% | +7.55483% |
| 1.5x slippage only (Group 15) | +10.8635% | +12.0130% |
| 1.5x fees and slippage (Group 12) | +1.07831% | +4.77152% |
| 2.0x fees and slippage (Group 13) | -9.97146% | -7.68098% |

Fees are the larger modeled sensitivity. Group 11's base full-history gross PnL is about 3,277 USDT, with about 1,800 USDT fees; fees consume roughly 55% of gross PnL. Even so, Group 14 remains positive under a 1.5x fee-only stress. The combined 1.5x stress leaves only a narrow full-history margin, and 2x combined costs turn both full-history and OOS negative.

Decision: Group 11 is the strongest research candidate so far, but not PAPER-ready. Before any promotion, verify the actual account fee tier and maker/taker execution mix, test realistic order-fill assumptions, and extend independent time/regime validation. Do not reduce modeled fees merely to preserve profitability.


## Calendar stability reporting

The offline runner now exports `reports/group11_calendar_breakdown.csv`. It reports both calendar-year and calendar-quarter slices for Group 11, including trade count, start/end equity, compounded period return, gross PnL, fees, funding, net PnL, win rate, profit factor and within-period drawdown. Trades are assigned by UTC exit timestamp and processed in exit-bar order; period returns use the actual sequential equity path rather than dividing net PnL by the original account balance. This is descriptive validation, not a strategy optimization.


Calendar CSV formatting was corrected and revalidated against the offline artifact. [run-matrix-backtest]


## Rolling OOS fold diagnostics

The offline runner now exports separate Group-7 and Group-11 walk-forward fold ledgers. Each row includes the frozen selected candidate, training return/drawdown, test-window dates, starting/ending equity, OOS return/drawdown, trade count, fees and funding. This allows checking whether aggregate OOS profits are broad-based or concentrated in a small number of monthly test windows. [run-matrix-backtest]


### Calendar and OOS concentration findings (Group 11 vs Group 7)

The corrected calendar CSV was parsed and checked: 17 rows, covering four calendar-year rows and thirteen quarter rows. The year-level compounded returns for Group 11 were -1.73% in the partial 2023 sample (3 trades), +4.57% in 2024, +1.58% in 2025, and +10.35% in 2026 through the last recorded exit on 2026-11-30. The 2026 result is therefore not a complete calendar year. Quarterly PF ranged from 0.39 (2025 Q3) to 2.34 (2026 Q4); 7 of 13 quarters were profitable.

The 30 monthly OOS folds show a more important concentration risk:

- Group 7: 14 positive / 16 negative folds; median fold return -0.223%; compounded OOS +1.5315%.
- Group 11: 17 positive / 13 negative folds; median fold return +0.362%; compounded OOS +15.1593%.
- Group 11 improved 16 folds, worsened 10, and was unchanged in 4 versus Group 7.
- Group 11's three strongest folds were 2025-02-23 to 2025-03-24 (+507 USDT), 2025-10-21 to 2025-11-19 (+433 USDT), and 2026-10-16 to 2026-11-14 (+710 USDT). Together they contributed about 1,651 USDT, more than the full OOS net gain of about 1,516 USDT; the other 27 folds combined were approximately -135 USDT.
- The worst Group-11 folds were 2026-02-18 to 2026-03-19 (-641 USDT), 2025-09-21 to 2025-10-20 (-461 USDT), and 2026-09-16 to 2026-10-15 (-346 USDT).

Group 11 is a clear improvement over Group 7 in this walk-forward sample, but its OOS aggregate is dominated by three unusually strong monthly windows. This is not yet evidence of a consistently profitable strategy across regimes. Keep research-only; do not promote to PAPER.


The fold-level OOS report now also retains the underlying trade-level ledger for Group 7 and Group 11, including fold number, trade timestamps, setup, side, sentiment, regime-strength bands and all realized PnL/cost components. This is needed to attribute unusually profitable or loss-making OOS windows to actual trades rather than relying only on fold aggregates. [run-matrix-backtest]


### Trade-level attribution of the 30 OOS folds

The new trade-level OOS ledgers contain 209 Group-11 trades and 222 Group-7 trades. Group-11 OOS PnL decomposes as follows:

| OOS setup | Trades | Net PnL |
|---|---:|---:|
| Downtrend pullback shorts | 172 | +1,443.63 USDT |
| Uptrend breakout longs | 37 | +72.30 USDT |

The uptrend breakout branch is close to flat (37 trades, approximately 1.05 PF); nearly all OOS net profit comes from downtrend pullback shorts. Within those shorts, fear sentiment contributed +992.05 USDT across 56 trades, neutral +605.54 USDT across 78 trades, while extreme fear lost -153.96 USDT across 38 trades. These are descriptive subgroups, not yet validated new entry filters.

The Group-11 greed filter changes the portfolio path: compared with Group 7, 31 Group-7 trades do not appear in Group 11, while 6 alternative trades appear in Group 11. The shared 271 trades also have a small aggregate PnL difference from equity-dependent sizing. Therefore, the improvement must not be described as simply removing 25 losing trades. Avoid further sentiment-band tuning until this interaction is tested on independent data.


The 209 Group-11 OOS trades have 77 winners and 132 losers (36.84% win rate), PF 1.16, gross PnL about 2,862.73 USDT, fees 1,414.19 USDT and funding +67.39 USDT. The five largest winning trades contribute about 1,110.28 USDT (73.2% of net OOS PnL); the ten largest winning trades contribute about 2,147.82 USDT (141.7% of net OOS PnL). Excluding those ten winners, the other 199 trades net approximately -631.90 USDT. This reinforces the concentration concern: the current positive OOS result depends heavily on a small number of large winners.


## OOS trade lifecycle review: winners versus stop-outs

A follow-up review of the 209 Group-11 walk-forward OOS trades compares realized winners and losers by holding time, exit reason, fees, sentiment and trend-strength band. This is an attribution exercise only; none of these descriptive splits is adopted as a new entry or exit rule.

- 77 winners / 132 losers; win rate 36.84%, average winning net PnL +140.52 USDT, average losing net PnL -70.49 USDT, realized payoff ratio about 1.99:1.
- Winners have a median holding time of 16.75 hours; losers 5.50 hours. The ten largest winners all exited at take-profit and had a median holding time of 18.63 hours. The ten largest losses all exited at stop-loss and had a median holding time of 4.63 hours.
- Across all OOS trades, 119 stop-loss exits lost 8,998.92 USDT net; 69 take-profit exits gained 10,523.08 USDT net; regime-transition exits (13) contributed -17.78 USDT; backtest-end exits (8) contributed +9.54 USDT.
- Fees total 1,414.19 USDT against 2,862.73 USDT gross net-positive portfolio contribution before costs; funding contributes +67.39 USDT. The edge therefore remains materially exposed to execution costs.
- The largest winners are not confined to one calendar quarter: the top ten are spread across 2024 Q3/Q4, 2025 Q1, 2026 Q1/Q2/Q4. However, fold-level concentration remains severe as documented above.
- In the 188 OOS trades that could be matched by entry timestamp to the full-history expanded signal ledger, median initial reward/risk was similar for winners and losers (about 2.44 versus 2.43). The initial stop/target ratio alone therefore does not explain which trades win. The 21 unmatched trades are retained in the OOS aggregate but excluded from this signal-feature comparison.

Trend-strength and sentiment bands do not provide a clean one-dimensional discriminator in this OOS sample. Stop-outs occur across moderate and strong trend labels; fear and neutral trades include both wins and losses. Do not add a trend-strength or sentiment threshold based on these splits.

The next diagnostic gap is intratrade path data: the current OOS ledger records entry/exit and signal-time context, but not maximum adverse excursion (MAE), maximum favorable excursion (MFE), or the sequence of regime/signal changes while each position is open. Without those fields, it is not possible to distinguish a poor entry from a stop that is too tight, or to verify whether a profitable trade temporarily endured comparable adverse movement. Add MAE/MFE and in-position regime snapshots to the research ledger before testing stop-management changes. Group 11 remains research-only and is not approved for PAPER.


### OOS excursion and regime-path audit fields

The walk-forward trade ledger is extended with MAE/MFE price excursions and initial-risk-normalized MAE-R/MFE-R, plus the sequence of confirmed regime labels observed while a trade remains open. MAE/MFE are calculated from 15m OHLC ranges between entry and exit. Because OHLC does not reveal intrabar event order, stop-loss and take-profit exit-candle excursions are explicitly flagged as ambiguous; regime-transition exits exclude the exit candle because the position closes at its open. The exit candle's close-derived regime label is also excluded from the in-position regime path to avoid lookahead.

This is diagnostic instrumentation only. It does not alter entries, exits, sizing, fills or risk limits. The expanded ledger must pass C++ CI and the full repository-local offline / 30-fold walk-forward workflow before the new fields are used for strategy conclusions. [run-matrix-backtest]
