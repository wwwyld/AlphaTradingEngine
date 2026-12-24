# Round 73 — Pre-transition lead/placebo test for ratio-gap movement

## Status

Design and reproducible workflow committed; execution pending.

- Script: `tools/research/ratio_gap_pretransition_placebo73.py`
- Workflow: `.github/workflows/round73-pretransition-placebo.yml`
- Parent: [Round 72 persistence horizons](./2026-12-24-ratio-gap-persistence-horizons-test-72.md)

## Question

Did the account-position ratio gap already move unusually before a confirmed price-state transition? If the event-control difference is already present before transition onset, the post-transition contrast may reflect a pre-existing drift rather than a newly emerging response.

## Design

- Reuse Round 72's 72 sampled dates, price-state threshold, three-bar confirmation rule, and joint pre-event realized-volatility/absolute-return matching.
- For each event, compare the 30m-to-5m pre-onset lead window against its matched stable control.
- Outcomes: absolute endpoint net displacement and cumulative path variation of G.
- Aggregate matched event-control differences within each date, then bootstrap dates.
- Verify every official Metrics and 5m Kline ZIP against the publisher SHA256 checksum.
- Report event counts, matched coverage, control reuse and control-window overlap.

## Interpretation rule

- If the pre-onset lead contrast is near zero while Round 72 post-confirmation contrasts are positive, the evidence is more consistent with a response emerging around/after the price transition than with a long pre-existing drift. It still does not establish causality.
- If the lead contrast is already positive and comparable to post-transition contrasts, the persistence interpretation is weakened: the ratio-gap movement may precede the price-state confirmation.
- If lead results vary materially by year or transition type, pooled results must not be generalized.

## Limits

This is a temporal placebo diagnostic, not a causal design. Metrics mapping and earliest availability remain uncertified; the sample is 72 selected dates, not a continuous three-year census; matched stable controls may be selected; G is relative composition, not actual position size or trader identity. No psychological, predictive, or trading-edge claim is permitted.
