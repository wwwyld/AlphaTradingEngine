# Sparrow / Strategy001 long-side replacement experiments

## Source of truth
The official source is `freqtrade/freqtrade-strategies/user_data/strategies/Strategy001.py`:
https://github.com/freqtrade/freqtrade-strategies/blob/main/user_data/strategies/Strategy001.py

The full Strategy001 rules are:
- 5m timeframe.
- Entry: EMA20 crosses above EMA50; Heikin-Ashi close is above EMA20; Heikin-Ashi candle is green.
- Exit signal: EMA50 crosses above EMA100; Heikin-Ashi close is below EMA20; Heikin-Ashi candle is red.
- `exit_profit_only = true`: the exit signal closes only a profitable trade.
- Minimal ROI: 5% from entry, 4% after 20 minutes, 3% after 30 minutes, 1% after 60 minutes.
- Stoploss: -10%.
- Trailing stop: disabled.
- Official order type mapping uses limit entry/exit and market stoploss.

## G28: simplified EMA-only diagnostic (historical result)
G28 was the first integration and is intentionally retained as a diagnostic, not treated as official Strategy001:
- Entry: EMA20/EMA50 golden cross only.
- Exit: the earlier simplified EMA50/EMA100 bearish-cross condition.
- It had no real protective stop or ROI ladder; 2x ATR was only a virtual sizing reference.
- It used the next executable 1m open market-fill adaptation.

Three-year portfolio OOS result (30 folds, 2024-05-29 through 2026-11-14):
- Final equity: 8,868.32 USDT; net return: -11.32%.
- Max drawdown: 41.29%; PF: 0.978; win rate: 31.92%.
- Sparrow EMA-only long: 571 trades, -1,901.01 USDT.
- Original shorts: 248 trades, +787.62 USDT.
- Dynamic grid: 193 trades, -18.29 USDT.
- This improved final equity by 541.90 USDT versus G9, but drawdown increased by 8.42 percentage points. G28 is not accepted as a profitable replacement.

## G29: full Strategy001 signal and exit rules
G29 implements the official EMA/Heikin-Ashi conditions, `exit_profit_only`, the 5%/4%/3%/1% ROI schedule, and -10% stoploss.
- Only the long-side trend strategy changes; original short signals and dynamic-grid logic remain.
- Shared account, 1% risk budget, 1x gross leverage cap, fees, slippage, funding and OOS folds remain common.
- Position sizing uses the real 10% stoploss distance and is then capped by the shared 1% risk budget.
- Strategy exit events are evaluated at the next executable 1m open and are ignored unless estimated net profit after fees/slippage/funding is positive.
- ROI and stoploss exits remain active regardless of `exit_profit_only`.
- ROI trigger prices are solved against net profit after entry/exit taker fees, execution slippage and funding settled to the trigger bar, rather than treating a raw +5% price move as +5% net ROI.

## First G29 run: diagnostic only, not accepted comparison

The first full G29 run completed on commit `66f8255`, but post-run ledger inspection found that G28/G29 had been passed the default `g1Signals` stream instead of G9's `breakoutSignals`. That changed which original short entries competed for the shared Trend slot. Its combined result is therefore not a valid one-variable comparison against G9 and must not be used to accept/reject the swap.

The first-run G29 long-side ledger is still useful as a diagnostic of the Strategy001 exit asymmetry, but accepted long entries can also be affected by shared-slot occupancy from the wrong short stream. Treat those figures as preliminary only. A corrected rerun now passes the exact G9 `breakoutSignals` stream into both G28 and G29.

## Execution-model limitation
The official Strategy001 source configures limit entry and exit orders. G29 currently uses the already-established perpetual-market adaptation: market fills at the next executable 1m open with taker fees and configured slippage. The exact original limit price, time-in-force, expiry and non-guaranteed fill rules have not been established. Therefore G29 is a full-signal/ROI/stoploss port with an explicit market execution adaptation, not an exact reproduction of Freqtrade's limit-order fill model.

## Acceptance
Compare G29 against G9 on the same full-history OOS folds. Review net return, drawdown, PF, win rate, fees, slippage, funding, trade count, long/short/grid contribution, MAE/MFE, and fold/year consistency. Do not accept based on win rate alone. No live orders are enabled.
