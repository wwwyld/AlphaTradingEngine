# Round 45 — Cross-year Binance Metrics/Kline window alignment replication

Date: 2026-12-24  
Workflow: [GitHub Actions run 51470076743](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470076743)  
Conclusion: success

## Research question

Round 44 found that, in six late-2026 sample days, Metrics `create_time` aligned with the Kline whose `open_time` was five minutes earlier. This round tests whether that relationship holds across 2024, 2025 and 2026.

## Data and integrity

Six dates were sampled across the three years:
- 2024-03-15
- 2024-09-15
- 2025-03-15
- 2025-09-15
- 2026-03-15
- 2026-09-15

All six Metrics archives and all six 5m Kline archives were available. All 12 official ZIP files had corresponding checksum files and passed SHA256 validation. Each date contained 288 Metrics rows and 288 valid Kline bars.

Artifact: [round45-cross-year-alignment-51470076743](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470076743/artifacts/17720607538)

## Method

For each Metrics `create_time`, compare `sum_taker_long_short_vol_ratio` with the Kline-derived base-asset taker buy/sell ratio:

`taker_buy_base_volume / (volume - taker_buy_base_volume)`

Test Kline `open_time` offsets of -10, -5, 0, +5 and +10 minutes. Compare log ratios using Pearson correlation and mean absolute log error (MAE). The -5 minute comparison has 287 matched pairs per date because the first boundary bar has no preceding Kline in the daily file.

## Results

| Date | Matched pairs | Correlation at -5m | Log-ratio MAE at -5m |
|---|---:|---:|---:|
| 2024-03-15 | 287 | 0.999466 | 0.003294 |
| 2024-09-15 | 287 | 0.999963 | 0.001420 |
| 2025-03-15 | 287 | 0.999934 | 0.001921 |
| 2025-09-15 | 287 | 0.998837 | 0.022275 |
| 2026-03-15 | 287 | 0.998851 | 0.016220 |
| 2026-09-15 | 287 | 0.999901 | 0.002068 |

Across six dates:
- Pearson correlation mean: 0.999492; range 0.998837–0.999963.
- Log-ratio MAE mean: 0.007866; range 0.001420–0.022275.
- The same-timestamp join had much lower correlations (approximately 0.067–0.253) and substantially higher log-ratio errors (approximately 0.349–0.648).

## Interpretation

The five-minute label offset replicated in all six samples across three calendar years. This substantially strengthens the Round 44 finding: for these samples, Metrics `create_time` should be joined to the Kline with `open_time = create_time - 5 minutes`, not to the Kline with the same timestamp.

The 2025-09 and 2026-03 samples have visibly larger MAE despite correlations near 1. The relationship is therefore highly linear/consistent but not numerically identical in every sample. Before production ingestion, quantify the ratio residuals and verify whether this reflects field aggregation/rounding or a schema semantic difference.

## Limits and next steps

- Six isolated days are still a small sample relative to the full archive; this does not certify every day or every historical schema version.
- This is a timestamp/field alignment test, not a behavioral-causality or trading-edge test.
- Next audit: expand to more dates per quarter and inspect residual distribution, ratio scale, zero/edge cases, and the official meaning of `create_time` and `sum_taker_long_short_vol_ratio`.
- Do not merge these fields into the three-year research panel until the expanded audit and residual checks pass.

**Conclusion level:** strong cross-year replication of the five-minute offset in six sampled days; not yet full-history schema certification.
