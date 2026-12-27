# Round 71 — Transition-type-stratified ratio-gap response

<badge>GitHub Actions verified</badge>

## Reproducibility

- Workflow run: [51518132840](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51518132840) — success.
- Artifact: `17740027496`, `round71-transition-type-stratified-51518132840`, 1,906,931 bytes.
- Script: `tools/research/ratio_gap_transition_type_stratified71.py`
- Parent design: Round 70 joint matching (pre-event realized volatility + absolute trailing-1h return).
- The artifact contains 72 daily Metrics ZIPs and 72 daily 5m Kline ZIPs. All 144 publisher checksums were verified by the script.

## Question

Is the pooled post-transition difference common to all price-state transitions, or is it concentrated in range exits?

The four transition types are range→up, range→down, up→range, and down→range.

## Overall matched sample

At zero timestamp offset:

- 72 sampled dates processed; 62 dates contributed matched date-level estimates.
- 312 confirmed transitions; 197 matched events (63.1% overall coverage).
- Control reuse: 0; overlapping control windows: 0.
- The pooled post-window date-level median event-minus-control absolute G-change was +0.01043 in Round 70. Round 71 decomposes this pooled pattern by transition type.

## Transition-type results

Date-level medians and bootstrap intervals resample dates, not individual 5-minute events.

| Transition type | Confirmed | Matched | Coverage | Valid dates | Post median event-control | 95% date-bootstrap CI | Positive / negative dates |
|---|---:|---:|---:|---:|---:|---:|---:|
| Range→down | 99 | 87 | 87.9% | 46 | +0.01176 | [+0.00516, +0.01853] | 39 / 7 |
| Range→up | 116 | 98 | 84.5% | 52 | +0.00851 | [+0.00559, +0.01223] | 42 / 10 |
| Down→range | 47 | 7 | 14.9% | 6 | -0.01158 | [-0.03365, +0.00356] | 1 / 5 |
| Up→range | 50 | 5 | 10.0% | 5 | -0.02103 | [-0.04501, +0.02990] | 1 / 4 |

## Findings

1. The pooled post-transition pattern is concentrated in range→directional transitions. Both range→down and range→up have positive date-level medians, confidence intervals above zero, and positive differences on most contributing dates.
2. Trend→range estimates are negative in their date-level medians, but their match coverage is only 10–15%, and only five or six dates contribute. Their confidence intervals include zero. These are not reliable estimates of a general trend-exit response.
3. The distinction matters: it is not justified to say “every price-state transition changes the account/position ratio gap in the same way.” The evidence in this sample is narrower: range exits are associated with larger post-window absolute G changes than matched stable-state controls.
4. Match coverage is highly asymmetric across transition classes. The matched trend→range subset may be unusually easy to match and is likely selected; do not compare its point estimate to the high-coverage range-exit estimates as if all four classes were equally represented.

## Interpretation guardrails

- G is a relative account/position ratio composition measure, not absolute exposure, trader identity, or evidence that a group is buying/selling.
- Metrics fields remain candidate mappings; historical REST row-level reconciliation and earliest public availability are incomplete.
- Post-transition changes are outcomes after the event, not predictors of the event.
- Matching on pre-event realized volatility and absolute trailing-1h return cannot remove unmeasured confounding or selection bias.
- The sample is 72 selected dates, not a continuous three-year census. Date-bootstrap intervals do not correct selection of dates or all serial dependence.
- This is not a causal, psychological, predictive, or trading-edge test.

## Next research question

Test persistence of the range-exit response at non-overlapping post-event horizons: 5–30m, 30–60m, and 60–120m, using the same matched controls and date-clustered inference. Treat this as temporal characterization, not as a forecast.
