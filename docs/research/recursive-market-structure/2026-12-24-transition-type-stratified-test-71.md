# Round 71 — Transition-type-stratified ratio-gap response

## Status

Design and reproducibility code are committed. The GitHub Actions execution has not yet been observed; no Round 71 empirical result is claimed in this document until its artifact is inspected.

- Script: `tools/research/ratio_gap_transition_type_stratified71.py`
- Workflow: `.github/workflows/round71-transition-type-stratified.yml`
- Parent design: Round 70 joint matching (pre-event realized volatility + absolute trailing-1h return).
- Parent report: [Round 70](./2026-12-24-joint-volatility-return-matching-test-70.md)

## Question

Does the post-transition difference in absolute ratio-gap movement appear across all price-state transition types, or is the pooled result concentrated in range exits?

The four predeclared transition types are:

- range→up
- range→down
- up→range
- down→range

## Method

Round 71 reuses the Round 70 event definition, ±0.50% trailing-1h price-state threshold, date set, timestamp alignment offsets, 13-bar event/control window geometry, and greedy no-replacement joint matching on pre-event realized volatility and absolute trailing-1h return.

For each date and transition type, the script records:
- all confirmed events;
- matched events and match coverage;
- event and control absolute G changes before and after transition;
- within-date event-minus-control differences.

Inference is performed across dates, not by treating 5-minute bars or events as independent observations. The report will show date-level medians and a date bootstrap interval. Small transition classes must remain explicitly exploratory; no pooled conclusion will be generalized to them.

## Interpretation guardrails

- G is a relative account/position ratio composition measure, not absolute exposure or trader identity.
- Metrics fields remain candidate mappings; historical REST row-level reconciliation and earliest public availability are incomplete.
- Post-transition changes are outcomes after the event, not predictors of the event.
- Matching cannot remove unmeasured confounding or selection bias.
- This study is not a causal, psychological, or trading-edge test.

## Expected decision

If the pooled Round 70 result is driven mainly by range→directional transitions, the next research step should investigate persistence and timing of the response in those two classes separately. If effects differ in sign or disappear under stratification, the pooled estimate must be treated as heterogeneous rather than as a general transition law.
