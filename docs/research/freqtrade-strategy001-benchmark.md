# Strategy001 isolated benchmark

## Purpose

Reproduce the public Freqtrade Strategy001 rules as a separate C++ research candidate. Do not alter G0-G14 or the existing short-breakout runner.

Upstream source:
- https://github.com/freqtrade/freqtrade-strategies/blob/main/user_data/strategies/Strategy001.py
- Upstream rule source is GPL-3.0; this document describes the rules independently.

## Frozen source rules

- Signal timeframe: 5m.
- Indicators: EMA(20), EMA(50), EMA(100), Heikin-Ashi open and close.
- Entry long: EMA20 crosses above EMA50 on the completed 5m candle; HA close > EMA20; HA open < HA close.
- Exit signal: EMA50 crosses above EMA100 on the completed 5m candle; HA close < EMA20; HA open > HA close.
- Stoploss: -10%.
- ROI table: at age 0-19 minutes, 5%; at 20-29 minutes, 4%; at 30-59 minutes, 3%; at 60+ minutes, 1%.
- trailing_stop: false.
- use_exit_signal: true.
- exit_profit_only: true.
- ignore_roi_if_entry_signal: false.
- Entry/exit order type declared as limit; stoploss market.

## Important fidelity notes

1. The exit EMA condition is an upward EMA50/EMA100 crossover in the upstream file. Do not silently change it to a downward cross.
2. The ROI table is time-dependent and may close a position before the exit signal.
3. The exit signal is profit-only in the upstream configuration. Stoploss remains active.
4. The upstream file declares limit entry/exit orders. A backtest must explicitly document its fill model; it must not assume every limit order fills merely because the candle touched a price.
5. The original is a spot long-only strategy. The benchmark must not introduce short entries.
6. Generate indicators only from completed 5m bars. Execute no earlier than the next 1m bar to avoid lookahead.
7. Heikin-Ashi values are signal inputs only; fills and PnL use real OHLC prices.
8. A 1m OHLC bar that touches both stop and ROI/target cannot reveal event order. Resolve conservatively (stop first) and count ambiguous bars.

## Required benchmark outputs

- One continuous three-calendar-year BTCUSDT replay, same data window and initial capital as the isolated short-only benchmark.
- 10,000 USDT initial equity; maximum gross leverage 1x; risk budget 1%.
- Explicit fees, slippage and historical funding treatment. Since upstream is spot, funding must be zero for a spot-equivalent benchmark; if run on perpetuals, label it as a perpetual adaptation and charge funding.
- Annual, quarterly and monthly equity/PnL summaries.
- Trade ledger with entry/exit timestamps, prices, quantity, gross PnL, fees, slippage, funding, net PnL, exit reason, MFE/MAE.
- Metrics: net return, max drawdown, profit factor, win rate, expectancy, exposure, trade count, ambiguous-bar count.
- Separate ablation: source exit crossover (EMA50 crosses above EMA100) versus corrected bearish crossover (EMA50 crosses below EMA100). The latter is a modified strategy, not the source strategy.
- No parameter optimization on the same three-year sample before reporting the frozen baseline.

## Status

- Upstream source inspected.
- Isolated Git branch created.
- C++ implementation, parity tests, execution integration and full-period backtest are not yet complete.
