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

Corrected three-year portfolio OOS result (30 folds, 2024-05-29 through 2026-11-14), using the exact G9 breakout signal stream for the unchanged short side:
- Final equity: 9,437.85 USDT; net return: -5.62%.
- Max drawdown: 36.79%; PF: 0.9878; win rate: 32.24%.
- Sparrow EMA-only long: 586 trades, -1,631.28 USDT.
- Original breakout shorts: 152 trades, +1,080.95 USDT.
- Dynamic grid: 174 trades, -11.82 USDT.
- Versus G9, final equity improves by 1,111.43 USDT, but max drawdown worsens by 3.92 percentage points. PF remains below 1. G28 is not a profitable replacement.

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

## Corrected three-year comparison

All three groups below use the same 30 OOS folds and full local BTCUSDT 1m history, 2024-05-29 through 2026-11-14. G28/G29 use the exact same `breakoutSignals` stream as G9 for the original short side; grid rules, shared account and costs are unchanged.

| Metric | G9 baseline | G28 EMA-only long | G29 full Strategy001 long |
|---|---:|---:|---:|
| Final equity | 8,326.42 | 9,437.85 | 9,167.99 |
| Net return | -16.74% | -5.62% | -8.32% |
| Max drawdown | 32.87% | 36.79% | 22.43% |
| Profit factor | 0.9371 | 0.9878 | 0.8556 |
| Win rate | 28.52% | 32.24% | 69.07% |
| Trades | 1,108 | 912 | 375 |
| Positive 30-day folds | 14/30 | 14/30 | 13/30 |

G28 improves ending equity by 1,111.43 USDT versus G9, but drawdown is 3.92 percentage points worse and PF remains below 1.
G29 improves ending equity by 841.57 USDT and reduces drawdown by 10.44 percentage points versus G9, but PF is only 0.8556 and 13/30 folds are positive. Neither group is profitable; G29 is not accepted as a profitable strategy.

### Sleeve contribution and opportunity cost

| Sleeve | G9 trades / net PnL | G28 trades / net PnL | G29 trades / net PnL |
|---|---:|---:|---:|
| Trend long | 246 / -2,750.60 | 586 / -1,631.28 | 250 / -527.09 |
| Original trend short | 243 / +1,111.76 | 152 / +1,080.95 | 62 / -298.55 |
| Dynamic grid | 619 / -34.74 | 174 / -11.82 | 63 / -6.37 |

The short signal formula is unchanged, but the Strategy001 long positions remain open longer and consume the shared Trend slot/risk budget. G29 therefore executes 74.5% fewer original shorts than G9 and 89.8% fewer grid trades. This opportunity cost is part of the actual shared-account result, not a change to the short or grid signal rules.

### Strategy001 long exit asymmetry

In the corrected G29 ledger, long trades are:
- 250 total; net PnL -527.09 USDT; win rate 88.8%; PF 0.789.
- 221 ROI exits: +1,963.52 USDT total, average +8.88 USDT.
- 28 stoploss exits: -2,492.64 USDT total, average -89.02 USDT.
- 1 profitable EMA exit: +2.03 USDT.
- Average win/loss implies a break-even win rate of about 90.95%, above the observed 88.8%.
- Median holding time is 19.66 hours; mean is 67.01 hours. Stoploss trades have a median hold of about 6.7 days.

This is the central weakness: after 60 minutes the source strategy accepts only 1% ROI, while the stoploss remains -10%. A high win rate is not enough when the average loss is about ten times the average win. Longer-held long positions also block short and grid opportunities in the shared account.

## Next controlled exit ablation

Because G29's long side has an 88.8% win rate but still negative PF, the next experiment changes only its exit asymmetry. Entry EMA/Heikin-Ashi conditions, original G9 short signal stream, grid, 1% risk budget, 1x leverage, fees, slippage, funding and OOS folds stay fixed.

- G29 control: ROI 5%/4%/3%/1%, stoploss 10%.
- G30: ROI 5%/4%/3%/2%, stoploss 10%.
- G31: ROI 5%/4%/3%/1%, stoploss 5%.
- G32: ROI 5%/4%/3%/2%, stoploss 5%.

This is a predeclared 2x2 ablation, not an optimization claim. The G30-G32 implementation and ledger export are now wired into the full three-year workflow; pending CI/backtest verification.

 Compare PF, net return, max drawdown, positive folds, average win/loss, holding time, and the short/grid trades displaced by longer long holds. A better win rate alone is not an acceptance criterion.

## Execution-model limitation
The official Strategy001 source configures limit entry and exit orders. G29 currently uses the already-established perpetual-market adaptation: market fills at the next executable 1m open with taker fees and configured slippage. The exact original limit price, time-in-force, expiry and non-guaranteed fill rules have not been established. Therefore G29 is a full-signal/ROI/stoploss port with an explicit market execution adaptation, not an exact reproduction of Freqtrade's limit-order fill model.

## Acceptance
Compare G29 against G9 on the same full-history OOS folds. Review net return, drawdown, PF, win rate, fees, slippage, funding, trade count, long/short/grid contribution, MAE/MFE, and fold/year consistency. Do not accept based on win rate alone. No live orders are enabled.
