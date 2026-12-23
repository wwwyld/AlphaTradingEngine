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
