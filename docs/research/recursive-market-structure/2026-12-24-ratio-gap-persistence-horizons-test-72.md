# Round 72 — Persistence of ratio-gap response after confirmed price-state transitions

## Status

Execution and artifact verification completed successfully (2026-12-24).

- Script: `tools/research/ratio_gap_persistence_horizons72.py`
- Workflow: `.github/workflows/round72-persistence-horizons.yml`
- Parent evidence: Round 71 [transition-type stratification](./2026-12-24-transition-type-stratified-test-71.md)

## Question

After a price-state transition is confirmed, does the difference in absolute movement of the account/position ratio gap persist, fade, or reverse over successive windows?

## Design

The study reuses the 72 selected daily Metrics and 5m Kline samples from Round 71 and verifies Binance publisher SHA256 checksums for every downloaded object.

- Price state: trailing-1h return; up above +0.50%, down below -0.50%, otherwise range.
- Event: three consecutive bars in the new state, after at least three bars in the prior state.
- Anchor: confirmation time, the third consecutive new-state bar.
- Horizons: +5 to +30m, +30 to +60m, and +60 to +120m after confirmation.
- Event spacing: at least 27 five-minute bars, preventing overlapping event follow-up windows.
- Controls: same day, same pre-event state, stable throughout the full follow-up window, no event-window overlap, and at least 27 bars between control centers.
- Matching: same joint pre-event realized-volatility and absolute trailing-1h-return distance as Round 70/71; greedy global no-replacement matching.
- Primary inference: aggregate matched event-minus-control differences within each date, then bootstrap dates. Results are reported overall and separately for range→down, range→up, down→range, and up→range.

Two outcomes are kept distinct:
1. **Net displacement:** absolute difference between G at the two horizon endpoints.
2. **Path variation:** sum of absolute 5m G changes within the horizon.

The first measures where the gap ends relative to where the window began; the second measures total movement inside the interval. They should not be conflated.

## Important design trade-off

The longer follow-up requires a stricter sample than Round 71. The 27-bar spacing and stable-control requirement reduce event and control counts, especially for trend→range classes. Round 72 is therefore a persistence analysis on a more restrictive subset, not a direct extension with identical sample size.

## Interpretation limits

- G remains a relative composition measure, not absolute exposure, trader identity, or direct evidence of buying/selling.
- Metrics field mappings and earliest public availability are not fully certified.
- Stable controls are selected using their future stability during follow-up; this is descriptive matching, not a causal counterfactual.
- The 72 dates are selected samples, not a continuous three-year census.
- No causal, psychological, predictive, or trading-edge conclusion is permitted.


## Verified execution results

- GitHub Actions run: [51518801936](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51518801936), success.
- Artifact: `17740761782`; 145 files total, including 72 Metrics ZIPs, 72 5m Kline ZIPs, and the result JSON.
- All 144 publisher ZIP SHA256 checks passed.
- At zero timestamp offset: 217 confirmed events, 82 matched events (37.8% coverage), 47 dates with matched estimates. Control reuse = 0; control-window overlaps = 0; event-window overlaps = 0.
- The same event/control design was also evaluated at -5m and +5m offsets. Event/match counts remained 217/82 and all reuse/overlap counts remained zero; the primary horizon summary below uses zero offset.

### Overall matched event-minus-control differences

All values below are absolute changes in G, not BTC returns or strategy P&L. Date-level medians and 95% date-bootstrap intervals:

| Post-confirmation horizon | Net displacement median | 95% CI | Path variation median | 95% CI |
|---|---:|---:|---:|---:|
| +5–30m | 0.008591 | [0.005869, 0.012810] | 0.014633 | [0.008446, 0.017627] |
| +30–60m | 0.004816 | [0.001857, 0.008898] | 0.009786 | [0.005294, 0.015277] |
| +60–120m | 0.007011 | [0.003060, 0.013582] | 0.021288 | [0.011161, 0.030958] |

### Transition-type results and support

- Range→down: 35/69 matched (50.7%), 30 valid dates. Net-displacement medians were 0.011457, 0.006679, and 0.009325 across the three horizons. The 60–120m net-displacement CI crosses zero; path-variation intervals remain positive in all three windows.
- Range→up: 47/83 matched (56.6%), 35 valid dates. Net-displacement medians were 0.006398, 0.001940, and 0.005662; the +5–30m net CI crosses zero, while +30–60m and +60–120m net intervals are positive. Path-variation intervals are positive in all three windows.
- Down→range: 0/30 matched.
- Up→range: 0/35 matched.

The stricter full-horizon stable-control requirement leaves no matched trend→range events. Their persistence is therefore unestimated, not zero.

## Interpretation

The sampled range→directional transitions show a positive matched difference in G movement that remains observable beyond the first 30 minutes. This is compatible with a persistent post-transition structural response in the sampled data, but it does not establish that the price transition caused the response. It also does not establish psychological causation, prediction, or a trading edge.

## Additional limitations

- Match coverage is only 37.8% overall; the matched subset may be selected.
- The 72 dates are selected samples, not a continuous three-year census.
- Stable controls are selected using their future stability over the full follow-up, which limits causal interpretation.
- Metrics field mappings and earliest public availability remain uncertified; timestamp-offset robustness does not resolve availability-time semantics.
