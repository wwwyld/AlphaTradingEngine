# G14: G11 fixed 2R target and hold-through-regime exit experiment

This experiment adds one controlled exit-policy ablation to the existing G0-G13 shared-account tournament.

## Hypothesis

G11's trend entries are acceptable, but trend positions are being closed prematurely when the regime classifier changes state. G14 tests whether allowing the original position to continue until its initial stop or a fixed 2R target improves net expectancy.

## Frozen inputs

- Exact same G11 signal stream: long pullback in uptrend, short breakout in downtrend.
- Same regime classifier, candles, funding events, dynamic-grid schedule, shared account, risk budget, fees and slippage.
- Same position sizing and initial structural stop.
- No pyramiding; one trend position at a time.

## Sole exit-policy changes

- Recalculate the trend target from the actual entry fill and initial stop: target distance = 2.0 × initial price risk.
- Do not close trend inventory solely because the classified regime changes.
- Preserve immediate initial-stop execution.
- Preserve forced end-of-data liquidation for any position still open at the end of the sample.

## Evaluation

Compare G14 against baseline G11 using net PnL, return, max drawdown, profit factor, win rate, trade count, holding duration, fees, slippage, funding, MAE/MFE in R, and exit-reason distribution. Review the trade ledger and post-exit follow-through, not only aggregate return.

G14 is research-only. It does not replace G11 or enable live trading.

The execution unit test covers both long and short positions surviving a regime handoff before their 2R target is reached.

## G15: preserve 2.5R target, gate regime handoff at 2R

G15 addresses the narrower interpretation of "must reach 2R before exiting":

- Reuses the exact G11 entry stream, initial stop, sizing, costs, and shared-account execution.
- Preserves G11's original 2.5R take-profit target.
- A trend-regime handoff before 2R does not close the position; it becomes pending.
- The pending handoff closes only when the current price can exit at or above 2R.
- If the original entry regime returns before the 2R threshold is reached, the pending handoff is cancelled.
- Initial stop-loss remains active throughout.
- End-of-data settlement remains the unavoidable sample-boundary exception.

G15 is the cleaner test of a minimum 2R exit threshold. Compare it with G11 and G14 to separate the effect of the threshold gate from the effect of reducing the target from 2.5R to 2R.

## G16: apply the 2R gate only to long pullbacks

G16 follows the directional split in G11:

- Long pullback positions use the G15 minimum 2R handoff gate.
- Short breakout positions retain G11's immediate regime handoff.
- Both directions retain the original 2.5R target and initial stop.
- All entries, sizing, shared-account rules, funding, fees, and slippage remain unchanged.

This tests whether the 2R gate's effect is direction-dependent rather than imposing one exit policy on both G11 sleeves.
