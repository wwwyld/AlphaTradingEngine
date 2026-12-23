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

## Controlled exit ablation results

Because G29's long side has a high win rate but negative PF, the next experiment changed only its exit asymmetry. Entry EMA/Heikin-Ashi conditions, original G9 short signal stream, grid, 1% risk budget, 1x leverage, fees, slippage, funding and OOS folds stayed fixed.

| Group | Terminal ROI after 60m | Stoploss | Final equity | Net return | Max DD | PF | Win rate | Positive folds |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| G29 control | 1% | 10% | 9,167.99 | -8.32% | 22.43% | 0.856 | 69.07% | 13/30 |
| G30 | 2% | 10% | **9,583.38** | **-4.17%** | **16.06%** | **0.915** | 60.80% | **15/30** |
| G31 | 1% | 5% | 8,495.24 | -15.05% | 26.95% | 0.879 | 58.61% | 12/30 |
| G32 | 2% | 5% | 8,763.10 | -12.37% | 25.14% | 0.898 | 48.34% | 12/30 |
| G33 | 3% | 10% | 9,630.56 | -3.69% | 17.54% | **0.924** | 47.15% | 15/30 |

Sleeve net PnL:
- G30: Strategy001 long -432.09 USDT; original shorts +16.78; grid -1.30.
- G33: Strategy001 long -476.25 USDT; original shorts +113.22; grid -6.42.
- G31: Strategy001 long -1,259.26; original shorts -238.65; grid -6.86.
- G32: Strategy001 long -1,157.34; original shorts -69.80; grid -9.76.

The evidence so far:
- Raising the terminal ROI from 1% to 2% with a 10% stoploss materially improves the portfolio and reduces drawdown, but G30 still loses money and PF remains below 1.
- Tightening the stoploss to 5% is harmful in both tested ROI settings. It increases long stoploss counts and worsens net return.
- G30 is the best drawdown configuration, while G33 has the best net return/PF of the tested set. Both still lose money; G33's max drawdown is 1.48 percentage points worse than G30.
- G33 improves final equity by only 47.18 USDT versus G30, with 15/30 positive folds. Its yearly OOS net PnL is +168.98 USDT in 2024, -1,030.97 in 2025, and +492.55 in 2026. The aggregate improvement is not stable across years.
- G33 long trades remain negative (-476.25 USDT); its overall improvement comes partly from a different short/grid opportunity mix. It is not accepted as profitable.
- Repeatedly tuning these same three years would increase data-snooping risk. Further parameter search should stop here until a genuinely untouched validation period or a new structural hypothesis is available.


## Execution-model limitation
The official Strategy001 source configures limit entry and exit orders. G29 currently uses the already-established perpetual-market adaptation: market fills at the next executable 1m open with taker fees and configured slippage. The exact original limit price, time-in-force, expiry and non-guaranteed fill rules have not been established. Therefore G29 is a full-signal/ROI/stoploss port with an explicit market execution adaptation, not an exact reproduction of Freqtrade's limit-order fill model.

## Acceptance
Compare G29 against G9 on the same full-history OOS folds. Review net return, drawdown, PF, win rate, fees, slippage, funding, trade count, long/short/grid contribution, MAE/MFE, and fold/year consistency. Do not accept based on win rate alone. No live orders are enabled.


## G29 stop-loss path and shared-slot opportunity audit

The corrected G29 trade ledger was re-analysed trade by trade (250 Strategy001 long trades, including 28 stoploss exits).

### Stop-loss path

For the 28 long stoploss trades:
- Total net loss: -2,492.64 USDT; mean loss: -89.02 USDT.
- Median holding time: 160.93 hours; mean holding time: 211.57 hours.
- Mean MFE: 0.0486R; maximum MFE: 0.1384R.
- 0/28 reached +0.25R MFE; 3/28 reached +0.10R; 14/28 reached +0.05R.
- All 28 ultimately reached approximately 1R adverse excursion (mean MAE 1.0278R).
- By entry year: 2024 had 8 stopouts / -769.63 USDT (mean MFE 0.035R); 2025 had 12 / -1,045.59 USDT (0.055R); 2026 had 8 / -677.43 USDT (0.052R). The low favourable excursion is present in all three calendar years, not just one isolated year.

This does not look like a trailing-profit problem: none of the stoploss trades ever developed a meaningful favourable excursion. A trailing stop activated at 0.5R, 1R or 2R would not have protected these trades. The next causal question is whether the entry conditions systematically select weak/late long impulses or transition/range regimes.

### Shared Trend-slot opportunity cost

Compared with G9, G29 executed 62 original-short trades instead of 243. Matching by exact 1m entry timestamp:
- 32 short entries occurred in both ledgers.
- 211 G9 short entries did not occur in G29.
- The G9 baseline outcome for those 211 unmatched shorts was +1,340.80 USDT net (73 winners, 138 losers; PF 1.129; win rate 34.6%).
- 192/211 (91.0%) of those unmatched short entries arrived while a G29 Strategy001 long position was active.
- Of the 211 unmatched G9 short entries, 62 arrived while a G29 long whose entry regime was `range` remained active. Those 62 G9 baseline short outcomes sum to +1,352.56 USDT (27 winners, PF 1.490). Another 61 were blocked by up-impulse longs (-99.46 USDT baseline), 57 by transition longs (+239.50), 12 by down-impulse longs (-504.30), and 19 occurred with no active G29 long (+352.50). This overlap attribution is counterfactual and does not assume every short could have filled unchanged; it helps explain why the range gate is the first structural test.
- The remaining 19 unmatched shorts had +352.50 USDT baseline net PnL; 192 overlapping entries had +988.31 USDT baseline net PnL.

This is a counterfactual opportunity-cost estimate, not a claim that every missed trade would necessarily have filled identically under a different account path. It is nevertheless strong evidence that the long positions' shared Trend-slot occupancy suppressed many profitable baseline short opportunities.

The 32 exact-time matched shorts lost -229.05 USDT in G9 versus -302.36 USDT in G29. Different shared-account equity and position sizing can explain some PnL difference even where entry timestamps match. G29 also had 30 additional short entries at other timestamps for +3.81 USDT net.

Annual original-short sleeve net PnL was: G9 = +780.38 (2024), +78.80 (2025), +252.58 (2026); G29 = -749.42 (2024), -777.11 (2025), +1,227.97 (2026). G29's short results are therefore highly concentrated in 2026, while it failed to preserve the baseline short contribution in 2024 and 2025.

### Grid opportunity cost

G9 executed 619 grid trades and G29 executed 63. The 556 G9 grid trades without a G29 entry-time match summed to -28.58 USDT net in the G9 baseline. This suggests that lost grid activity is not the main source of the portfolio deterioration; the original short sleeve is the material opportunity-cost channel.

### Conclusion

Portfolio net improvement versus G9 decomposes as: trend-long sleeve +2,223.51 USDT (G9 -2,750.60 to G29 -527.09); original-short sleeve -1,410.31 USDT (G9 +1,111.76 to G29 -298.55); grid sleeve +28.37 USDT (G9 -34.74 to G29 -6.37). Net improvement is +841.57 USDT. The swap reduces long losses, but most of that benefit is surrendered through lost/different short execution.

The evidence points to two separate defects in the Strategy001 portfolio swap:
1. Its 28 long stopouts contribute -2,492.64 USDT and almost never show meaningful MFE before stopping.
2. Its long holding periods occupy the shared Trend slot and suppress a large number of otherwise profitable G9 short entries.

Therefore, do not try to fix G29 only by adding trailing take-profit. The next experiment should first diagnose the 28 long entries' pre-entry regime/impulse quality, then test a portfolio rule that does not let a weak long signal block an eligible short. Keep the original G9 baseline and G29 unchanged as controls.


## G34: causal 4h range-entry gate (single structural hypothesis)

The G29 diagnostics classify the last completed 4h regime using only data available before the 5m signal:
- Up impulse: 24h return >= +2% and 24h path efficiency >= 0.42.
- Down impulse: 24h return <= -2% and efficiency >= 0.42.
- Range: absolute 24h return <= 0.75% and efficiency <= 0.32.
- Otherwise: transition.

G34 keeps the official Strategy001 EMA/Heikin-Ashi entry and all G29 exit rules unchanged, but rejects new long entries only when the last completed 4h regime is `range`. The 4h bars are reconstructed from complete UTC-aligned 5m bars; incomplete 4h groups are ignored. A signal is evaluated against the latest 4h candle whose close is no later than the completed 5m signal close, so the filter does not use an unfinished 4h candle.

This is a one-rule structural test motivated by the G29 ledger:

| Last completed 4h regime | Long trades | Stoploss exits | Long net PnL |
|---|---:|---:|---:|
| Down impulse | 15 | 0 | +140.99 USDT |
| Range | 51 | 11 | -637.07 USDT |
| Transition | 102 | 7 | +222.04 USDT |
| Up impulse | 82 | 10 | -253.05 USDT |

The range bucket's 11 stopouts lost -984.74 USDT, partly offset by 40 ROI winners (+347.67 USDT). The up-impulse bucket is also negative: its 10 stopouts lost -875.51 USDT against 71 ROI winners (+620.42 USDT). Transition and down-impulse buckets were positive. G34 deliberately rejects only range entries; up-impulse remains untouched so the range hypothesis is isolated. This is an experiment, not an accepted strategy; compare it with G29 on identical 30 OOS folds and inspect freed short opportunities as well as the long sleeve.


### G34 completed three-year result

G34 completed the same full 1m-history, 30-fold OOS run (2024-05-29 through 2026-11-14):
- Final equity: 9,365.48 USDT; net return: -6.35%; max drawdown: 18.78%; PF: 0.9035; win rate: 63.33%; 409 trades; 16/30 positive folds.
- Versus G29, final equity improves by 197.49 USDT, max drawdown falls by 3.65 percentage points, and PF improves by 0.0479. It still loses money and is not accepted.

The improvement is not from repairing the Strategy001 long sleeve:
- G34 long: 241 trades, -522.45 USDT, 27 stoploss exits totaling -2,517.89 USDT.
- G29 long: 250 trades, -527.09 USDT, 28 stoploss exits totaling -2,492.64 USDT.
- G34 original short: 75 trades, -97.72 USDT, versus G29's 62 trades and -298.55 USDT.
- G34 grid: 93 trades, -14.35 USDT, versus G29's 63 trades and -6.37 USDT.

Thus the portfolio improvement is almost entirely a +200.84 USDT change in the short sleeve, partly offset by a -7.99 USDT grid deterioration. The long sleeve barely changes and its stoploss burden remains.

Short execution is path-dependent. G34 opened 40 shorts absent from G9 (+1,017.96 USDT), but all 40 arrived while G9 already had an active short position. G34's 35 exact-time matched G9 shorts lost -1,115.68 USDT. Meanwhile, 208 G9 short entries were absent from G34; 183 arrived during an active G34 long and 25 during an active G34 short. Their G9 baseline PnL was +2,265.51 USDT. These are shadow opportunities, not guaranteed fills, but they show that a single shared Trend slot remains a major source of path dependence.

The 526 G9 grid entries absent from G34 all occurred while a G34 Trend position was active; their G9 baseline PnL was only -19.68 USDT. Grid opportunity cost is secondary to trend-slot contention.

Fold consistency remains weak:
- 2024: -630.34 USDT across 8 folds, 3 positive.
- 2025: -731.94 USDT across 12 folds, 5 positive.
- 2026: +727.75 USDT across 10 folds, 8 positive.

G34 improves G29 in 2024/2025 but gives back part of that improvement in 2026. It is a useful structural diagnostic, not a profitable strategy.

## G35: exact G9 short-only control

G6 is not an exact control for G29/G34 because it removes longs from the G1 matrix signal stream, not from G9's breakout-only stream. G35 therefore copies the exact G9 `breakoutSignals`, clears only the Uptrend/long entries, and retains the original breakout short signals, dynamic grid, shared capital, costs, risk limits and 30 OOS folds. G35 provides the fair control for deciding whether any Strategy001 long sleeve adds value over the same short/grid system.

### G35 completed three-year result

G35 completed the same full 1m-history, 30-fold OOS run:
- Final equity: 10,956.16 USDT; net return: +9.56%; max drawdown: 14.60%; PF: 1.0734; win rate: 28.42%; 862 trades; 15/30 positive folds.
- The 9.56% cumulative return over roughly 900 days is about 3.78% annualized; it is nowhere near a 10% monthly target.
- Sleeve contribution: original trend shorts 243 trades / +990.90 USDT; dynamic grid 619 trades / -34.74 USDT. There are no long trades.
- Fold net by year: 2024 +353.91 USDT (4/8 positive); 2025 +501.14 (7/12); 2026 +101.11 (4/10). All three yearly fold aggregates are positive, but only half the individual folds are positive and the total 2.5-year return is modest. This is a positive research baseline, not yet a production acceptance.

G35 materially outperforms every tested Strategy001 long replacement:
- Versus G29, G35 has 1,788.18 USDT more ending equity, 7.83 percentage points lower max drawdown, and PF 1.073 versus 0.856.
- Versus G34, G35 has 1,590.69 USDT more ending equity.
- The G35 result shows that the short/grid system has a positive aggregate edge without a long sleeve. It also establishes that adding Strategy001 longs is not required for the current system to make money.

### G35 risk concentration audit

The positive total is fragile and must not be presented as a stable daily-profit system:
- The 243 trend shorts have a 33.74% win rate, PF 1.077, average winner +168.72 USDT and average loser -79.78 USDT. The edge relies on asymmetric winners, not frequent small wins.
- The 619 grid trades lose -34.74 USDT net. The short sleeve supplies essentially all portfolio profit.
- Only 110 of 329 active exit-days were positive; 219 were negative. Only 13/31 exit months and 6/11 exit quarters were positive.
- The longest consecutive losing trade sequence was 28 trades (2026-07-02 through 2026-07-28); the longest consecutive losing exit-day sequence was 17 days (2026-07-02 through 2026-08-12), totaling -450.26 USDT.
- The best month was 2026-06 at +1,099.60 USDT. Removing that one month makes the full-period net -143.44 USDT. The best quarter was 2026-Q2 at +1,047.32 USDT; removing it makes the full-period net -91.15 USDT.
- The five largest short winners total +1,223.34 USDT, more than the entire +990.90 USDT short-sleeve net. Removing those five trades makes the short sleeve -232.44 USDT and the full portfolio -267.18 USDT.
- The worst quarter was 2026-Q3 at -1,159.72 USDT, largely offsetting the strong 2026-Q2 result.

G35 is therefore a better research baseline than any tested long-sleeve combination, but its edge is concentrated in a few large winners and has long losing periods. Do not deploy it live from this result alone. The untouched 2026-11-15 onward forward holdout is required before considering even paper acceptance.

### G35 untouched forward holdout: 2026-11-15 to 2026-11-30 15:59:59 UTC

A forward-only run was performed after the 3-year research window ended on 2026-11-14. It used local 1m market data and the last fully funded minute available in the committed funding archive. The holdout lasted 15 days and 16 hours; it is a small sanity check, not a statistically sufficient acceptance sample.

G35 short-only + grid:
- Initial equity: 10,000 USDT; final equity: 10,147.60 USDT; net return: +1.476%.
- Max drawdown: 3.12%; PF: 1.220; win rate: 33.33%; 15 trades; max consecutive losses: 4.
- All 15 trades were original trend shorts; there were zero grid trades.
- Five winners totaled +818.31 USDT; ten losers totaled -670.71 USDT. Average winner +163.66 USDT; average loser -67.07 USDT.
- Fees: 83.08 USDT; slippage metric: 33.23 USDT (execution prices already include slippage); net funding: +3.53 USDT.

The same holdout also produced:
- G29 and G34: final equity 10,196.39 USDT (+1.964%), PF 1.485, max DD 3.53%, 14 trades. G29's six long trades lost -48.20 USDT; its eight original shorts made +244.59 USDT. G34 matched G29 because none of those six long entries were classified as 4h range.
- G36: final equity 10,186.39 USDT (+1.864%), PF 1.460, max DD 3.62%, 13 trades.
- G35 underperformed G29/G34 by 48.80 USDT in this short holdout, even though G35 was substantially better over the full 3-year period. The difference comes from the path-dependent short trade population; it does not prove the Strategy001 long sleeve is profitable, because its six long trades lost money.

This forward sample is directionally consistent with the short-only baseline making money, but it is only 15 trades and contains no grid fills. It cannot overturn the 3-year comparison or validate a production edge. Continue collecting untouched data before making a live-trading decision.

### G36 completed three-year result

G36 rejects both 4h range and up-impulse long entries, retaining only transition and down-impulse entries. It completed the same 30-fold OOS test:
- Final equity: 9,287.03 USDT; net return: -7.13%; max drawdown: 17.00%; PF: 0.8722; win rate: 61.44%; 376 trades; 17/30 positive folds.
- Sleeve contribution: Strategy001 long 211 trades / -402.77 USDT; original shorts 64 trades / -292.80 USDT; grid 101 trades / -17.40 USDT.
- The long sleeve still has 23 stoploss exits totaling -2,162.69 USDT, offset by 187 ROI exits totaling +1,758.89 USDT. The long sleeve remains negative even after filtering out the two historically negative G29 entry regimes.
- Within G36, the remaining down-impulse longs were 36 trades / -303.54 USDT; transition longs were 175 trades / -99.23 USDT. The G29 regime bucket averages did not transfer to the new shared-account trade population: once earlier entries are filtered, different later signals occupy the freed slot and can lose too.
- Fold net by year: 2024 -594.39 USDT (4/8 positive); 2025 -602.63 (6/12); 2026 +484.05 (7/10). It remains negative in two of three yearly aggregates.

### Decision after G35/G36

The strongest tested portfolio is currently G35: original breakout shorts plus unchanged grid, with no long sleeve. G29, G34 and G36 all remain negative. G34/G36 show that regime filters can change which shorts get executed, but they do not make the Strategy001 long sleeve profitable or preserve the short-only baseline.

Do not continue mining 4h regime filters on these same three years. Keep G35 as the research baseline and G29/G34/G36 as failed long-sleeve controls. The next meaningful acceptance step is an untouched forward period / paper run with the exact G35 configuration, tracking fees, slippage, funding, drawdown and monthly stability. No live orders are enabled.


## G36: range plus up-impulse gate

G36 applies both causal 4h gates: reject entries when the last completed 4h regime is either `range` or `up_impulse`. The hypothesis is that the 5m EMA/Heikin-Ashi cross can either chop in a range or arrive late after an already-extended 4h upside impulse. G36 keeps down-impulse and transition entries, while preserving all G29 exits, sizing, short signals, grid, fees, slippage, funding and OOS folds. It is compared against G29, G34 and the exact G9 short-only control G35; no parameter sweep is intended.


## Final three-year comparison: G35 short-only control versus Sparrow long variants

All figures below use the same 30 OOS folds, full local BTCUSDT 1m history, 1x gross leverage cap, shared 1% risk budget, taker fees, slippage and funding.

| Group | Final equity | Net return | Max DD | PF | Win rate | Trades | Positive folds |
|---|---:|---:|---:|---:|---:|---:|---:|
| G9 original breakout long+short+grid | 8,326.42 | -16.74% | 32.87% | 0.937 | 28.52% | 1,108 | 14/30 |
| G29 Strategy001 long + original short/grid | 9,167.99 | -8.32% | 22.43% | 0.856 | 69.07% | 375 | 13/30 |
| G34 Strategy001, reject 4h range | 9,365.48 | -6.35% | 18.78% | 0.903 | 63.33% | 409 | 16/30 |
| G35 exact G9 breakout short-only + unchanged grid | **10,956.16** | **+9.56%** | **14.60%** | **1.073** | 28.42% | 862 | 15/30 |
| G36 Strategy001, reject range and up impulse | 9,287.03 | -7.13% | 17.00% | 0.872 | 61.44% | 376 | 17/30 |

G35 removes only G9's 246 executed long trades. It retains the same 243 original breakout short trades and 619 grid trades. Its sleeve PnL is +990.90 USDT from shorts and -34.74 USDT from grid, for +956.16 USDT net. The 30-day folds are mixed (15 positive / 15 negative), but each calendar year is positive: +353.91 USDT in 2024, +501.14 in 2025, and +101.11 in 2026.

G35 ends +2,629.75 USDT above G9, +1,788.18 above G29, and +1,590.69 above G34. This is the strongest tested portfolio result and the fairest control for evaluating the long sleeve: the short signal stream and grid remain unchanged while only longs are removed.
G35's short trades by completed 4h regime were: down impulse 74 / +55.31 USDT / PF 1.014; range 63 / +334.02 / PF 1.110; transition 97 / +727.73 / PF 1.141; up impulse 9 / -126.16 / PF 0.774. The up-impulse sample is only nine trades, so it is a research lead rather than enough evidence to impose another filter.

G36 removes both 4h range and up-impulse long entries. It lowers drawdown versus G29/G34, but remains negative (-7.13%, PF 0.872). Its trend long sleeve is -402.77 USDT, original short sleeve -292.79, and grid -17.40. The extra up-impulse gate therefore does not rescue the long sleeve or the portfolio.

### Research decision

Do not accept G29, G34 or G36 as the production long-side replacement. Stop tuning the Strategy001 long sleeve on this same three-year sample. Retain G35 as the current best research baseline (short breakout + unchanged grid, no trend longs), while keeping the Sparrow variants on this isolated branch as rejected/diagnostic experiments. Any future long-side hypothesis needs a genuinely untouched validation period before it can challenge G35.
