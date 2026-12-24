# Round 70 — Joint pre-event volatility and absolute-return matching

## Status

This is a preliminary offline replication using the exact daily Metrics/Kline ZIP files embedded in Round 68 artifact `17740151956`. The source ZIPs had already passed Binance publisher SHA256 checks in the Round 68 workflow. The Round 70 GitHub Actions job is still running; its artifact must be inspected before this report is considered execution-verified.

- Script: `tools/research/ratio_gap_transition_event_study70.py`
- Workflow run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51517469328

## Question

Does the post-transition increase in absolute ratio-gap movement remain when stable-state controls are matched on both pre-event realized volatility and absolute trailing-1h return, rather than volatility alone?

## Method

The event definition, date set, timestamp offsets, gap calculation, and event/control window geometry are retained from Round 68 at the ±0.50% state threshold.

For each date, controls are selected without replacement using a standardized Euclidean distance over two pre-event covariates:
- trailing 1h realized volatility;
- absolute trailing 1h return.

The control must remain in the event's prior price state across its full 13-bar window, must not overlap any event window, and selected control windows must not overlap each other. Matching is greedy, not randomized.

## Preliminary zero-offset result

- Confirmed transitions: 312.
- Matched event/control pairs: 197 (63.1%).
- Dates with at least one matched pair: 62.
- Control reuse: 0.
- Overlapping control windows: 0.

Across the 62 valid dates, the median daily event-minus-control difference in absolute G change was:
- Pre-transition window: +0.00181; bootstrap 95% CI [-0.00123, 0.00416]; 34 positive days and 28 negative days.
- Post-transition window: +0.01043; bootstrap 95% CI [0.00481, 0.01421]; 52 positive days and 10 negative days.

The matched pairs were predominantly range exits:
- range→down: 87;
- range→up: 98;
- down→range: 7;
- up→range: 5.

## Comparison with Round 68

Round 68 matched on realized volatility alone and produced 195 pairs. The zero-offset post-window median daily difference was +0.00872 (95% CI [0.00630, 0.01427]). Adding absolute trailing return produced 197 pairs and a post-window difference of +0.01043 (95% CI [0.00481, 0.01421]).

The direction and broad magnitude therefore survive this additional pre-event matching variable in the offline replication. This is not proof that confounding has been removed: the match is still observational, the matched subset is selected, and unmeasured factors remain.

## Interpretation and limits

The result is consistent with a larger post-transition change in the relative account-position ratio gap around range→directional transitions, even after matching controls on two pre-event price-context variables.

It does not show that G predicts transitions; the post window occurs after the transition. It does not establish causality, crowd psychology, absolute exposure changes, or a trading edge. Candidate Metrics field mappings and earliest public availability remain uncertified.

## Next test

After the GitHub Actions artifact is inspected, test transition-type-specific effects and compare pre/post changes in price volatility and return distributions. Preserve unmatched events in the report so match-selection effects remain visible.
