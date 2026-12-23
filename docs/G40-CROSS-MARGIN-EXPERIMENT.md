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

The mark-price preparation script must fail closed on gaps and must produce the same native cache format as the existing KlineCsvCache reader. A full G40 run must assert exact timestamp alignment between trade and mark-price series.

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

The sizing helper targets wallet equity × 5, then reserves the opening taker fee before approving quantity. With 10,000 USDT, 5x and a 0.05% opening fee, the maximum affordable notional is approximately 49,875.31 USDT (about 4.9875x wallet equity). The contract's initial-margin leverage remains 5x; account notional/equity is slightly below 5x because the opening fee is paid from the same wallet. Both values must be reported separately.

The old 1% stop-risk cap must not silently resize G40 back toward 1x. G40 reports stop risk as a diagnostic and applies the cross-margin/available-collateral gate instead. The stop-risk amount and the liquidation boundary are separate risk measures.

## Required acceptance output

- Full three-year run with strict trade/mark timestamp alignment.
- Trade ledger with requested and filled notional, quantity, actual account leverage, initial margin, stop risk, fees, slippage, funding, liquidation price and exit reason.
- Count and timestamps of liquidations.
- Daily equity and margin-balance path; annual, quarterly and monthly summaries.
- Comparison against the frozen 1x G39/G35 short baseline on the same dates and signals.
- K-line replay with entry, stop, target, mark-price liquidation boundary and liquidation events.
- No profitability claim until build, unit tests, data continuity, and the full run all pass.

## Implementation status

The independent branch currently contains the cross-margin math module, fee-aware 5x sizing, unit tests, and a strict mark-price cache preparation script. The existing shared execution loop has not yet been wired to the mark-price series or liquidation events, so this is not yet a runnable G40 backtest.


## G40 execution implementation status

The dedicated execution path now exists in:

- `include/research/G40CrossMarginShortExecution.h`
- `include/research/G40CrossMarginShortBacktest.h`
- `tests/g40_cross_margin_short_execution_tests.cpp`

`G40CrossMarginShortBacktest::runG9` generates the same decision-matrix, breakout-only trend stream used by G9's `BreakoutOnly` experiment, then retains only Downtrend short signals. It passes an empty long stream and an empty grid schedule into the existing strategy adapter. The execution engine independently rejects any non-Trend or non-Short order.

The minute engine validates exact trade/mark candle timestamp alignment, sizes each entry from the current wallet balance at the configured leverage while reserving entry commission, settles short funding with the correct sign, and records per-minute cross-margin snapshots. It checks mark-price liquidation before traded-price stop/target handling. The liquidation trigger price includes configured taker fee, liquidation fee, and liquidation execution slippage so the simulated close does not spend collateral that the trigger equation failed to reserve.

This is an execution primitive and G9 signal adapter, not yet a completed historical G40 report. The offline runner still needs to load the generated `BTCUSDT_markPrice_1m.csv`, load an explicit versioned margin-tier schedule and liquidation-fee assumption, call `runG9` over the full requested date window, and export monthly/quarterly/yearly results and replay data. Until that runner is wired and the three-year job completes, do not quote G40 profitability or claim the full historical test has run.


## Running the offline G40 experiment

The dedicated CLI is now wired:

```bash
./build/binance_trader --g40-cross-margin \
  --start-ms=1701388800000 \
  --end-ms=1796083140000 \
  --cache-dir=data/historical/binance_um/BTCUSDT
```

It requires these local files in the cache directory:

- `BTCUSDT_1m.csv`, `BTCUSDT_15m.csv`, `BTCUSDT_1h.csv`, `BTCUSDT_4h.csv`
- `BTCUSDT_markPrice_1m.csv` from `scripts/prepare_btcusdt_mark_prices.py`
- `funding_events.csv`
- `BTCUSDT_margin_brackets.csv`

The margin file must use this exact header:

```csv
notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate
```

Each row belongs to a dated schedule. Use this exact header:
```csv
effective_from_ms,notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate
```
For each effective timestamp, include a complete contiguous tier schedule from notional zero to the unbounded final tier. The liquidation fee rate must be consistent across rows in that schedule. Effective timestamps must be strictly increasing between schedules, and the first schedule must be effective on or before the backtest start. The runner intentionally stops if this file is absent or invalid; it will not invent exchange maintenance tiers.

The runner now switches maintenance tiers and liquidation-fee rates by each row group's effective timestamp. Historical fidelity still depends on supplying authentic dated Binance BTCUSDT bracket snapshots for the entire window. A single schedule can be supplied as a scenario, but it must be labelled a fixed-tier sensitivity run, not exact historical exchange liquidation replay.

The runner preserves M15/H1/H4 warmup history, but executes only the requested 1m trade/mark window. Signals from before the requested start are prevented from opening a new position. Outputs are written to `reports/g40/`:

- `G40_summary.txt`
- `G40_trades.csv`
- `G40_margin_minutes.csv`
- `G40_monthly_breakdown.csv`
- `G40_quarterly_breakdown.csv`
- `G40_yearly_breakdown.csv`

The report includes the full minute-level margin state needed for a later browser K-line replay. Yearly and quarterly aggregation and the visual replay publisher remain follow-up work.


The mark-price preparation step also checks for isolated gaps inside Binance monthly archives. A gap of up to 1,000 missing minutes is repaired from Binance's public Futures mark-price kline endpoint, with every returned timestamp and OHLC row validated. The historical backtest remains offline; only cache preparation requires network access for such repairs. Large gaps or incomplete API responses still fail closed.

A dedicated GitHub Actions job is available for the full run. It is triggered by a push commit message containing `[run-g40-cross-margin]`; it materializes the local trade/funding caches, prepares the mark-price cache, requires the explicit margin-tier CSV, builds the engine, runs the requested 36-month window, and uploads the reports. It will not run a partial or tier-guessed backtest.
