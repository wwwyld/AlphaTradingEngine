# Trend entry-mode tournament (G8-G10)

## Purpose

## Funding timestamp granularity

Binance funding settlement timestamps in the normalized archive can be a few
milliseconds after the corresponding 1m candle open (the current archive has
3,288 events, with 1,177 timestamps not exactly divisible by 60,000 ms; the
largest offset is 26 ms). The minute-resolution simulator requires event times
to match a 1m candle open exactly. The offline loader therefore maps each
settlement timestamp to the containing 1m candle open, and rejects the row
unless the recorded mark-price source timestamp equals that candle open.
Funding is applied at that minute's opening processing point, before new entries
on that minute. This is an explicit 1m-resolution approximation, not tick-level
settlement timing.

## Validation execution

The offline matrix workflow is gated by the `[run-matrix-backtest]` commit-message marker. A skipped workflow is not a passing backtest. Any change affecting experiment behavior or trade-ledger diagnostics must be followed by a marked push so the complete local-history build, sentiment preparation, and walk-forward matrix run execute against that exact commit.


Identify whether trend losses are primarily associated with pullback entries, breakout entries, or the combined condition. This is a controlled offline experiment, not a production strategy change.

## Groups

- G8: force PullbackOnly for every eligible trend-regime bar.
- G9: force BreakoutOnly for every eligible trend-regime bar.
- G10: force Combined for every eligible trend-regime bar.

All three groups retain both long and short directions. They share the same causal regime stream, decision-matrix `allowEntry` gate and risk multiplier, minute execution data, grid configuration, initial equity (10,000 USDT), max risk fraction (1%), max gross leverage (1x), taker fee (0.05%), slippage assumption (2 bps), and funding events.

The override bypasses only the decision matrix's choice between TrendPullback and TrendBreakout. It does not disable the decision matrix's `allowEntry` gate or alter regime classification.

## Outputs

Each group exports a trade ledger and a fold ledger, plus summary metrics: final equity, net return, maximum drawdown, trade count, win rate, profit factor, fees, slippage, funding, and trend/grid trade counts.

Trade ledgers retain side and exit reason so long/short and stop/target/handoff attribution can be calculated independently.

## Interpretation rules

1. Compare net return, drawdown, profit factor, and fold consistency together; do not select by training PnL.
2. Treat G8-G10 as a shared-account portfolio comparison. Different signal counts alter margin use and compounding, so also compare trade-level metrics by side.
3. Do not interpret direction ablations as deployable strategies. Both directions remain enabled in G8-G10.
4. Slippage is reported as execution cost and is already reflected in fill prices/gross PnL; never subtract it a second time.
5. No live order submission is enabled by this experiment. PR #23 and PR #24 are not modified.
6. This tournament does not yet prove correct position sizing versus actual stop distance; that is a separate follow-up audit.

## Decision gate

No entry mode becomes the new default solely because it wins this single historical window. Require positive net expectancy after costs, acceptable drawdown, stability across OOS folds and both market directions, and a separate stop-distance/position-risk audit before proposing a production change.

## Direction-specific follow-up (G11-G12)

The first tournament showed material direction asymmetry: breakout-only produced a positive short trend sleeve but a negative long trend sleeve. The follow-up keeps both directions active while changing only the entry-mode assignment by direction:

- G11: long = PullbackOnly; short = BreakoutOnly.
- G12: long = BreakoutOnly; short = PullbackOnly.

Both groups retain the same matrix allowEntry/risk gates, regime stream, execution model, grid, fees, slippage, funding and risk limits. This is a diagnostic comparison, not permission to disable either direction or deploy a strategy based on one historical window. Both variants are evaluated by the same offline workflow.

## Execution-quality diagnostics

The shared execution trade ledger now exports:
- initial stop price and initial modeled risk in USDT (including stop-fill slippage and round-trip taker-fee allowance used by entry sizing);
- MAE/MFE in price units and in R multiples of the entry-to-stop distance;
- stop-gap loss in USDT, measured from the theoretical stop to the raw market exit price before execution slippage; execution slippage remains a separate ledger field.

MAE/MFE are calculated from 1-minute candle highs/lows. For the entry minute, the candle range may include price movement before the actual fill; treat these two metrics as bar-level estimates, not tick-accurate path reconstruction. Stop-gap loss is zero for non-stop exits and excludes execution slippage, which is separately recorded and already reflected in realized PnL.

A deterministic execution regression test covers a 20-unit long with a 97 stop from a 100 fill: modeled initial risk is 60 USDT, and a gap exit at 95 records 40 USDT of stop-gap loss separately from the realized trade PnL.

## Entry-signal attribution follow-up

The shared portfolio adapter now copies the strategy's closed-candle signal features onto each trend entry order. The execution engine preserves those immutable values through position lifetime and writes them into the final trade record. The G8-G12 trade CSVs export:

- signal close and 15m ATR;
- 15m trend EMA;
- H1/H4 fast and slow EMA values;
- prior high/low and swing high/low;
- breakout distance, stop distance and target distance in ATR units;
- pullback-detected and breakout-confirmed flags.

The feature values describe the signal candle, not the later 1m fill candle. They are not recomputed from exit-time data. Dynamic-grid trades have zero/default signal features because these fields describe trend-strategy signals; attribution must filter sleeve=trend before interpreting them. The group column identifies G8-G12 and therefore the assigned entry mode; side identifies long/short. The combination of group, side, signal features, MAE/MFE, exit reason, and fold date supports post-trade stratification without disabling either direction.

The next analysis should compare feature distributions and outcome rates by group, side, fold, and exit reason. It must report sample counts and avoid claiming causation from a single historical window. Any candidate filter must be evaluated as a separate C++ controlled experiment with both long and short entries retained.

The signal-attribution schema change is validated through the same local-history G8-G12 matrix workflow; the run must rebuild from this branch and export the expanded trade ledgers before any feature/outcome conclusions are accepted.


## First signal-attribution findings (G8-G12 artifact, 2026-12-16)

The PR #27 offline matrix completed successfully and exported all five G8-G12 trade ledgers with the signal-feature columns. Attribution filtered to `sleeve=trend`; grid trades were excluded. The combined five-group ledgers contain 3,175 trend trades.

### G9 side-level outcome

| Metric | Long | Short |
|---|---:|---:|
| Trades | 246 | 243 |
| Net PnL (USDT) | -2,750.60 | +1,111.76 |
| Win rate | 28.86% | 33.74% |
| Net profit factor | 0.807 | 1.091 |
| Mean MFE of winners | 2.57R | 2.50R |
| Mean MFE of losers | 0.64R | 0.71R |

Most losing trades did not develop enough favorable excursion before exit. This is consistent with weak entry follow-through, but does not by itself identify the causal signal defect.

### Exploratory H4 trend-strength stratification

For each side independently, trades were divided into three equal-count buckets by absolute H4 fast/slow EMA spread divided by the signal ATR. G9 results:

| Side | H4 strength bucket | Trades | Win rate | Net PnL (USDT) |
|---|---|---:|---:|---:|
| Long | Weak | 82 | 36.6% | +720.22 |
| Long | Middle | 82 | 26.8% | -1,280.32 |
| Long | Strong | 82 | 23.2% | -2,190.50 |
| Short | Weak | 81 | 30.9% | -419.76 |
| Short | Middle | 81 | 29.6% | -209.53 |
| Short | Strong | 81 | 40.7% | +1,741.05 |

This is a post-hoc exploratory split of the inspected OOS window. The bucket boundaries were not selected on a separate training sample, and these results must not be treated as an unbiased estimate of a deployable filter. They motivate a candidate hypothesis only: long entries may be more vulnerable when H4 trend strength is already extreme, while short entries may benefit from stronger H4 downside structure. Any follow-up must test this with causal, fold-local thresholds or a properly untouched holdout, retaining both directions and the same shared-account execution/cost/risk rules.

### Interpretation cautions

- H1 and H4 directional EMA alignment was present in 100% of G9 long and short trend trades. It is therefore not a useful discriminator inside this already-gated sample.
- In G9, `breakout_confirmed` is true for every trend trade, while `pullback_detected` is also true for 78.3% of longs and 74.5% of shorts. These flags describe detected signal conditions and are not mutually exclusive labels for the selected entry mode.
- H4 strength tertiles are descriptive only. Do not hard-code the observed cut points or switch off either direction.
- The signal fields are captured from the closed 15m signal candle. MAE/MFE remain 1m bar-level approximations, not tick-accurate paths.
- G9 remains the best of G8-G12 by portfolio return, but it is still unprofitable overall (-16.74% return, 32.87% max drawdown, PF 0.937). No strategy is approved for deployment.
