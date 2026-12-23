# G40: G9 short-only with 5x cross margin

## Frozen experiment definition

- Base strategy: the original G9 confirmed trend-breakout short signal stream.
- Direction: short only. Long signals are removed.
- Grid: disabled. No grid orders or range mean-reversion orders are admitted.
- Other strategy sleeves: disabled.
- Starting wallet balance: 10,000 USDT.
- Margin mode: cross.
- Requested leverage: 5x.
- Target notional: current marked account equity multiplied by 5.
- Position overlap: prohibited; the inherited G9 trend sleeve is single-position.
- Execution: existing 1m execution path, with Binance USD-M mark-price 1m OHLC for margin/liquidation checks.
- Costs: existing taker fee and slippage assumptions plus historical funding events.
- Research only: no live order path.

## Data window

The repository contains 36 monthly BTCUSDT mark-price 1m archives from 2023-12 through 2026-11. The canonical three-year test window is therefore 2023-12-01 through 2026-11-30 UTC. Ordinary trade-price 1m archives extend farther into December 2026, but mark-price archives currently stop at November; those extra trade-price days must not be appended to a mark-price-based liquidation test.

The mark-price preparation script checks official daily archives and the public API. Binance's public-data repository documents that BTCUSDT mark-price 1m candles at 2024-08-12 10:02–10:03 UTC are absent from monthly archives, available daily archives and the REST endpoint. These are real source gaps, not safe carry-forward intervals. The cache uses a non-price placeholder only to preserve the minute timeline and writes each gap to `BTCUSDT_markPrice_1m_gaps.csv`. The G40 engine refuses to open or hold a position during a gap; it may proceed only if the account is flat throughout every unavailable minute. No interpolation is treated as market data.

## Cross-margin accounting

For the current G9 single-position short-only experiment, wallet balance is shared collateral:

- Margin balance = wallet balance + short unrealized PnL.
- Initial margin = position notional / 5.
- Maintenance margin = notional × tier maintenance rate − tier maintenance amount.
- Liquidation is triggered when margin balance falls to or below maintenance margin, using mark price rather than last-trade price.
- Funding and commissions change wallet balance and therefore move the liquidation threshold.
- The liquidation price must be solved against the maintenance tier containing the resulting notional, not blindly against the tier at entry.

The new model intentionally requires an explicit bracket schedule. It has no silent default MMR. Historical bracket snapshots are not currently stored in the repository; any chosen schedule must be named and versioned as an assumption, and a conservative MMR stress run must accompany the base run. Binance documents tiered maintenance margin and the formula above; current bracket data is not proof of the historical schedule for every date in this three-year sample.

## 5x sizing and fees

The sizing helper targets wallet equity × 5, then reserves the opening taker fee before approving quantity. With 10,000 USDT, 5x and a 0.05% opening fee, the maximum affordable notional is approximately 49,875.31 USDT. The opening fee leaves approximately 9,975.06 USDT of account equity, so approved notional / post-fee equity remains exactly 5x. The report records target notional, approved notional and actual post-fee leverage separately.

The old 1% stop-risk cap must not silently resize G40 back toward 1x. G40 reports stop risk as a diagnostic and applies the cross-margin/available-collateral gate instead. The stop-risk amount and the liquidation boundary are separate risk measures.

## Required acceptance output

- Full three-year run with strict trade/mark timestamp alignment.
- Trade ledger with target and approved notional, quantity, actual account leverage, initial margin, stop risk, entry/exit slippage, fees, funding, liquidation price and exit reason.
- Count and timestamps of liquidations.
- Daily marked equity and minute-level margin-balance path; annual, quarterly and monthly summaries.
- Comparison against the frozen 1x G39/G35 short baseline on the same dates and signals.
- K-line replay with entry, stop, target, mark-price liquidation boundary and liquidation events.
- No profitability claim until build, unit tests, data continuity, and the full run all pass.

## G40 execution implementation status

The dedicated execution path now exists in:

- `include/research/G40CrossMarginShortExecution.h`
- `include/research/G40CrossMarginShortBacktest.h`
- `tests/g40_cross_margin_short_execution_tests.cpp`

`G40CrossMarginShortBacktest::runG9` generates the same decision-matrix, breakout-only trend stream used by G9's `BreakoutOnly` experiment, then retains only Downtrend short signals. It passes an empty long stream and an empty grid schedule into the existing strategy adapter. The execution engine independently rejects any non-Trend or non-Short order.

The minute engine validates exact trade/mark candle timestamp alignment, sizes each entry from the current wallet balance at the configured leverage while reserving entry commission, settles short funding with the correct sign, and records per-minute cross-margin snapshots. It checks mark-price liquidation before traded-price stop/target handling. The liquidation trigger is based on mark-price equity versus maintenance margin using the official tier formula. Execution slippage, taker commission, and the insurance-clearance fee are applied after the trigger; the clearance fee is capped by remaining assets and is not charged on a bankrupt position.

This is an execution primitive and G9 signal adapter with a dedicated offline CLI and CSV report exporter. The full three-year run remains gated on authentic dated margin-tier snapshots and a successful end-to-end CI run; do not quote G40 profitability before those gates pass.


## Running the offline G40 experiment

The dedicated CLI is now wired:

```bash
./build/binance_trader --g40-cross-margin \
  --start-ms=1701388800000 \
  --end-ms=1796083199999 \
  --cache-dir=data/historical/binance_um/BTCUSDT
```

It requires these local files in the cache directory:

- `BTCUSDT_1m.csv`, `BTCUSDT_15m.csv`, `BTCUSDT_1h.csv`, `BTCUSDT_4h.csv`
- `BTCUSDT_markPrice_1m.csv` from `scripts/prepare_btcusdt_mark_prices.py`
- `funding_events.csv`
- `BTCUSDT_margin_brackets.csv`

The margin file must use this exact header:

```csv
effective_from_ms,affects_existing_positions,notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate
```

Each effective timestamp starts one complete contiguous tier schedule from notional zero through the final published notional cap. The engine does not extrapolate beyond that cap and fails closed if exposure exceeds the published range. Set affects_existing_positions to 1 only when the official Binance notice says already-open positions are affected; otherwise use 0. Rows belonging to the same effective timestamp must share that flag and liquidation fee rate. Effective timestamps must be strictly increasing, and the first schedule must be effective on or before the backtest start. The runner intentionally stops if this file is absent or invalid; it will not invent exchange maintenance tiers.

The committed tier file contains four dated BTCUSDT schedule snapshots reconstructed from Binance announcements:
- 2023-12-01: the "previous" table published in the 2023-12-24 update notice, used as the opening-window schedule because the archive starts before that update.
- 2023-12-24 09:35 UTC: updated tier schedule; existing positions were not affected.
- 2024-05-28 10:30 UTC: updated tier schedule; existing positions were not affected.
- 2025-06-17 06:30 UTC: updated tier schedule; existing positions were affected.

The 2025-08-19 BTCUSDT notice changed the maximum leverage of the first tier but did not change the maintenance rates or notional boundaries relevant to this 5x experiment. The 2026 BTCUSDT announcements reviewed did not show another BTCUSDT maintenance-tier change within the tested window.

The maintenance amounts in the CSV are derived from continuity between adjacent tier formulas because the announcements publish the rates and boundaries, while Binance's liquidation FAQ defines maintenance margin as notional × rate − maintenance amount. They are not copied as raw values from the announcement tables. The liquidation-clearance rate is set to 1.25% across all four periods using the currently published BTCUSDT trading-parameters value; this is an explicit fixed historical assumption, not proof that the fee rate was 1.25% throughout all three years. The 0.05% taker fee and 2 bps slippage are also fixed scenario assumptions.

Binance's announcements distinguish whether existing positions are affected by a tier update. The engine now honors that flag: non-retroactive changes apply only to new entries; retroactive changes also update the open position's tier schedule. The result is an announcement-backed tier replay with a fixed liquidation-clearance-fee assumption, not a claim of perfect reconstruction of every account-specific historical fee condition.

Sources:
- [Binance 2024-01-02 announcement (includes the 2023-12-24 BTCUSDT update)](https://www.binance.com/en/support/announcement/detail/d75c5ca94f704e96a6a4e55ffddfd65d)
- [Binance 2024-05-28 BTCUSDT tier update](https://www.binance.com/en/support/announcement/detail/aa735cd2d8bd4e7bb092179cf086e486)
- [Binance 2025-06-17 BTCUSDT tier update](https://www.binance.com/en/support/announcement/detail/e778988edec446038ad536bcb0c8d460)
- [Binance USDⓈ-M liquidation formula and maintenance-margin definition](https://www.binance.com/en/support/faq/detail/b3c689c1f50a44cabb3a84e663b81d93)
- [Binance current BTCUSDT liquidation-clearance fee parameter](https://www.binance.com/en/futures/trading-parameters/perpetual/)


The runner preserves M15/H1/H4 warmup history, but executes only the requested 1m trade/mark window. Signals from before the requested start are prevented from opening a new position. Outputs are written to `reports/g40/`:

- `G40_summary.txt`
- `G40_daily_equity.csv`
- `G40_price_bars_1m.csv` (trade and mark OHLC aligned minute by minute)
- `G40_mark_price_gaps.csv`
- `G40_trades.csv`
- `G40_margin_minutes.csv`
- `G40_monthly_breakdown.csv`
- `G40_quarterly_breakdown.csv`
- `G40_yearly_breakdown.csv`

The report includes daily marked equity, synchronized trade/mark OHLC bars for replay (with unavailable mark candles explicitly blank), minute-level margin state, yearly/quarterly/monthly performance tables, and stop-risk/slippage fields in the trade ledger. The browser K-line replay publisher remains follow-up work.


The mark-price preparation step also checks for isolated gaps inside Binance monthly archives. A gap of up to 1,000 missing minutes is repaired from Binance's public Futures mark-price kline endpoint, with every returned timestamp and OHLC row validated. The historical backtest remains offline; only cache preparation requires network access for such repairs. Large gaps or incomplete API responses still fail closed.

A dedicated GitHub Actions job is available for the full run. It is triggered by a push commit message containing `[run-g40-cross-margin]`; it materializes the local trade/funding caches, prepares the mark-price cache, requires the explicit margin-tier CSV, builds the engine, runs the requested 36-month window, and uploads the reports. It will not run a partial or tier-guessed backtest.


### Known source gap: BTCUSDT mark price, 2024-08-12

Binance's public-data issue tracker records the two missing 1m mark-price rows at 10:02 and 10:03 UTC. The report states that the corresponding monthly/daily archives and public REST queries return no rows, and that the official downloader cannot recover them. The G40 implementation therefore does not invent prices. If G9 has a short position open during either minute, the full cross-margin backtest must stop and report that it cannot prove liquidation safety for the requested three-year window. If the account is flat for both minutes, the backtest can continue, with the gaps visible in the provenance manifest.

Source: [Binance public-data issue #483](https://github.com/binance/binance-public-data/issues/483).


## Execution run

The 36-month G40 workflow is being executed against the committed local trade, mark-price, funding, and dated margin-tier inputs. Results are accepted only when the workflow completes and the report artifacts are inspected.

The gap-manifest CSV header parser strips the CR from Windows-style CRLF rows before comparing the schema.


## First complete three-year result (2023-12-01 to 2026-11-30 UTC)

The first full run completed against 1,578,240 aligned trade/mark minutes, 105,216 M15 warm-up bars, local funding events, and four dated BTCUSDT margin schedules. The two unavailable official mark-price minutes remain explicitly flagged; neither was interpolated. No open position crossed either unavailable minute.

Full-equity 5x baseline:
- Initial wallet: 10,000 USDT; final wallet: 257.714609 USDT; net return: -97.422854%.
- Maximum intraminute equity drawdown: 99.023607%; liquidations: 0; bankrupt: false.
- G9 short signals/orders: 1,481; accepted entries/closed trades: 295; rejected orders: 1,186.
- Wins: 94/295 (31.8644%). Exit reasons: 182 stop losses (all losing), 90 take profits (all winning), 23 trend-regime handoffs (4 winning).
- Stop-loss net PnL: -24,126.14 USDT; take-profit net PnL: +14,646.65 USDT; regime-handoff net PnL: -262.79 USDT.
- Fees: 1,859.03 USDT; positive short funding received: 358.47 USDT.
- Median stop-risk estimate: 6.19% of pre-entry wallet; 90th percentile: 14.42%; worst trade: 44.68%.
- 2024 alone ended down 88.89% from its opening equity. Its 86 trades produced -7,649.73 USDT realized net PnL.

A separate optional stop-risk cap was added without changing the default full-equity 5x baseline. The cap limits planned stop-distance loss to a fraction of pre-entry wallet; leverage remains a hard ceiling of 5x, so capped trades may use less than 5x. Full 36-month reruns completed for all three caps:

| Stop-risk cap | Final wallet | Net return | Max drawdown |
|---|---:|---:|---:|
| 0.5% | 9,891.19 USDT | -1.0881% | 11.2204% |
| 1.0% | 9,612.57 USDT | -3.8743% | 21.3104% |
| 2.0% | 8,562.23 USDT | -14.3777% | 37.8742% |
| Uncapped full-equity 5x | 257.71 USDT | -97.4229% | 99.0236% |

The 0.5% cap annual returns were 2023 -1.19%, 2024 -3.09%, 2025 +1.20%, and 2026 +2.07%. The signal sequence and trade count stayed the same across the risk-cap runs (295 trades), so the improvement is exposure control, not a signal improvement. All risk-cap variants still lost money over the complete window. The strategy is therefore not accepted as profitable.

Interpretation:
1. Full-equity 5x is rejected: it nearly exhausts the wallet without any liquidation event, because ordinary stop losses can consume a very large fraction of equity.
2. Risk sizing reduces the damage substantially, but even 0.5% planned stop risk does not make the strategy profitable over the full window.
3. 2024 Q1/Q2 and 2026 Q3 deserve the next signal-level investigation. The next research task is to attribute those losses to breakout failure, regime handoff, stop distance, holding time, and post-stop continuation before changing G9 rules.
4. The risk cap is a pre-fee stop-distance budget. Realized net loss can exceed it because of entry/exit fees, slippage, and gaps; it is not a guaranteed maximum loss.

Artifacts from the completed workflow:
- Full replay bundle: GitHub Actions artifact `g40-cross-margin-36-months`.
- Compact risk sensitivity bundle: GitHub Actions artifact `g40-stop-risk-sensitivity-36-months`.
- Run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51341399141

Both the regular build/test job and the dedicated G40 build/backtest job passed. The baseline and all three risk-cap runs completed successfully.


## Stop-out continuation study

Using the 1m trade-price replay bars, each stop-loss was followed forward for 1h, 4h, and 24h. This is a diagnostic of post-stop path, not a claim that holding beyond the stop would have been safe.

- Across all 182 stop-losses, 53.8% saw a later 1m low at or below the original entry price within 24h.
- In 2024 Q1/Q2, 43.8% of the 32 stop-outs saw a later low at or below entry within 24h, while 81.2% saw a further adverse high at least 1% above the stop exit within 24h.
- In 2026 Q3, 72.7% of 11 stop-outs later traded at or below entry within 24h, but 81.8% also printed a high at least 1% above the stop exit within 24h.

This does not support a blanket claim that stops are simply too tight: many stop-outs continued materially against the short before any later retracement. The next diagnostic therefore records each G9 signal's H1/H4 fast/slow EMA context, breakout distance, ATR and stop/target geometry. The signal timestamp is the M15 close; the corresponding next-minute entry is expected at signal close + 1 ms. These fields will let us distinguish a valid lower-timeframe pullback inside a higher-timeframe uptrend from a genuine multi-timeframe bearish setup.


## Weekly macro-context ablation (in progress)

Signal attribution shows that every exported G9 short signal already has H1 and H4 fast EMA below slow EMA. The weak point is therefore not simply H1/H4 direction disagreement. The 2024Q1/Q2 and 2026Q3 loss clusters occurred while the broader weekly/monthly market context was rising.

A single predeclared ablation is being tested: require the latest fully closed UTC weekly candle's 12-week momentum to be negative before a G9 short can enter. Weekly candles are built from the same 1m trade bars; partial first/last weeks are discarded; only weekly closes available at the M15 signal close are used. Missing 12-week history fails closed. No other G9 signal, stop, target, or execution rule changes.

Two variants are run against the unchanged baseline:
- Full-equity 5x with the weekly gate.
- The same weekly gate with a 0.5% planned stop-risk cap and 5x as the leverage ceiling.

Because the 36-month execution cache starts on 2023-12-01, the first 12 weeks do not have a complete 12-week momentum history. Those early signals are explicitly rejected as unavailable; this warm-up effect will be reported separately from positive-momentum gate rejections. The gate is a hypothesis test, not an accepted strategy change.


Retrospective signal-count cross-check from the full 1m replay bars: 1,481 eligible G9 short signals split into 733 with negative 12-week momentum, 694 with non-negative momentum, and 54 with unavailable 12-week history. The C++ run must reproduce these counts before its PnL comparison is accepted.


## Weekly 12-week macro gate: first full result

The C++ implementation reproduced the retrospective signal counts exactly:
- Raw eligible G9 short signals: 1,481.
- Passed negative 12-week weekly momentum: 733.
- Rejected because weekly momentum was non-negative: 694.
- Rejected because 12-week weekly history was unavailable: 54.
- Adapter orders after the gate: 733; accepted/closed trades: 150.

Results:
- Full-equity 5x plus weekly gate: final wallet 4,658.80 USDT (-53.4120%), max drawdown 86.9625%, 150 trades, 38.0% win rate, no liquidations. The macro gate alone does not make full-equity 5x acceptable.
- Weekly gate plus 0.5% planned stop-risk cap (5x remains only a ceiling): final wallet 11,529.16 USDT (+15.2916%), max drawdown 6.0389%, 150 trades, 38.0% win rate, no liquidations.
- Against the 0.5% risk-capped baseline without the weekly gate (-1.0881%, max drawdown 11.2204%), this combined variant improves total return by about 16.38 percentage points and cuts max drawdown by about 5.18 percentage points.

The positive result is exploratory, not accepted as proof of a robust edge. The 54 unavailable-history rejections include the first 12-week warm-up, so early 2023-12 through 2024Q1 opportunities are skipped by design. The 0.5% variant's +15.29% is only about 0.40% compounded per month over 36 months, far below the stated 10% monthly aspiration. It is not the requested full-equity 5x configuration: most entries use less than 5x because the stop-risk budget binds.

The current run also exposes a key limitation: the weekly gate does not protect the full-5x version from large stop losses. The next step is a small, predeclared 0.5%/1%/2% risk sensitivity under the same fixed weekly gate, followed by a walk-forward check. No live trading is authorized by these research results.


## Weekly-gated risk-budget curve

With the same fixed weekly gate and identical 150 accepted trades, the C++ reruns produced:

| Planned stop-risk cap | Final wallet | 36m return | Max drawdown | Mean actual gross leverage | Max actual leverage |
|---|---:|---:|---:|---:|---:|
| 0.5% | 11,529.16 | +15.2916% | 6.0389% | 0.437x | 1.684x |
| 1.0% | 13,159.99 | +31.5999% | 11.8408% | 0.875x | 3.370x |
| 2.0% | 16,489.84 | +64.8984% | 22.7252% | 1.720x | 5.000x |
| Uncapped full 5x | 4,658.80 | -53.4120% | 86.9625% | 5.000x | 5.000x |

The 1% and 2% caps are still not full 5x on every trade; they only allow leverage up to 5x. The 2% version reached 5x on some entries but averaged 1.72x. The uncapped full-5x version lost more than half the wallet even after the weekly gate.

Yearly returns for the weekly-gated 2% variant were +24.08% in 2024, +33.29% in 2025, and -0.29% in 2026. This concentration of gains in 2024-2025 and near-flat/negative 2026 performance is a material robustness warning. The 2% variant's +64.90% total return corresponds to about 1.40% compounded monthly, still far below 10% per month, and its 22.73% max drawdown is substantial.


## Joint weekly 4w + 12w gate hypothesis

A retrospective accepted-trade filter (not a full execution result) showed that requiring both 4-week and 12-week weekly momentum to be negative would retain 116 of the 295 baseline accepted trades, versus 139 for the 12-week-only gate. The approximate 0.5% and 2% risk-cap compounding estimates improved modestly, and the 2026Q3 accepted-trade subset fell from 6 to 1. This is only a screening observation: skipped entries can free the portfolio for later signals, so the accepted-trade ledger cannot replace a full engine replay.

The next full ablation uses the same G9 signals and execution rules, with both completed weekly horizons required to be bearish. It will compare full-equity 5x and 0.5%, 1%, and 2% planned stop-risk caps. Both weekly horizons are computed only from completed UTC weekly candles; unavailable 12-week history fails closed.


## Joint weekly 4w + 12w full-engine result

The C++ replay completed all four cases over the same 36-month window. The gate reproduced the expected signal filtering:
- Raw eligible G9 short signals: 1,481.
- Passed both negative weekly horizons: 623.
- Rejected: 858 (54 unavailable 12-week history; 804 with at least one non-negative required momentum).
- Adapter orders: 623; accepted/closed trades: 121.

| Configuration | Final wallet | 36m return | Max drawdown | Mean actual gross leverage | Max leverage |
|---|---:|---:|---:|---:|---:|
| Joint gate, uncapped full 5x | 8,603.15 | -13.9685% | 83.1935% | 5.000x | 5.000x |
| Joint gate, 0.5% stop-risk cap | 11,692.01 | +16.9201% | 3.8409% | 0.423x | 1.684x |
| Joint gate, 1% stop-risk cap | 13,556.83 | +35.5683% | 7.6182% | 0.847x | 3.370x |
| Joint gate, 2% stop-risk cap | 17,614.58 | +76.1458% | 14.9629% | 1.657x | 5.000x |

The joint 4w+12w gate outperformed the 12w-only gate at each risk cap in this sample. The 2% version produced +14.99% in 2024, +39.39% in 2025, and +9.90% in 2026. Its total +76.15% is about 1.59% compounded monthly, not 10% monthly. It had 121 trades, 48 winners (39.67%); 69 stop losses, 47 take profits, and 5 regime handoffs. All stop-loss trades lost money; all take-profit trades won.

This remains an in-sample research result. The joint gate was proposed after inspecting the same 2024-2026 failures, so it must not be treated as independent out-of-sample proof. Most importantly, even the joint gate with uncapped full-equity 5x still lost 13.97% and suffered 83.19% max drawdown. The positive risk-capped variants are not full 5x: 2% cap averaged only 1.657x actual gross leverage, although some entries reached the 5x ceiling. The full-equity 5x requirement remains rejected.


## Browser replay publication

A GitHub Pages build job now assembles the baseline and all risk/macro-gate artifacts into an interactive replay. It aggregates the exact 1m execution-price history into 15m, 1h, 4h, 1d, 1w and 1M candles; trade rows are clickable and show entry, stop, target, exit, fees, funding, leverage, and higher-timeframe context. The replay is published only after the full G40 workflow succeeds.

The replay builder converts unavailable weekly-momentum values to JSON null-safe defaults; chart markers are snapped to the selected candle timeframe so entry/exit markers remain visible on 15m through monthly charts.
