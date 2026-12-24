# Round 72 — Persistence of ratio-gap response after confirmed price-state transitions

## Status

Research design and reproducible workflow committed; execution pending GitHub Actions artifact verification.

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
