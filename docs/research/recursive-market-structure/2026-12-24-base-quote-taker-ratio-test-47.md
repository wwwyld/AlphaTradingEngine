# Round 47 — Kline base/quote volume ratio definition comparison

Date: 2026-12-24  
Workflow: [GitHub Actions run 51470381299](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470381299)  
Conclusion: success

## Question

Round 46 found persistent negative residuals on 2025-09-15 and 2026-03-15. One possible explanation was that Binance Metrics uses quote-volume basis while the first comparison used Kline base-volume fields. This round compares both Kline ratio constructions on identical aligned windows.

## Data and alignment

The same six dates from 2024–2026 were downloaded again. All 12 official ZIPs and SHA256 checks passed. For each date, 287 observations were joined using `Kline open_time = Metrics create_time - 5 minutes`.

Two Kline ratios were calculated:
- Base: `taker_buy_base_volume / (volume - taker_buy_base_volume)`
- Quote: `taker_buy_quote_volume / (quote_volume - taker_buy_quote_volume)`

Both were compared to Metrics `sum_taker_long_short_vol_ratio` in log space.

Artifact: [round47-base-quote-ratio-51470381299](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470381299/artifacts/17720693707)

## Results

| Date | Base MAE | Quote MAE | Base mean log bias | Quote mean log bias |
|---|---:|---:|---:|---:|
| 2024-03-15 | 0.003294 | 0.003260 | -0.000375 | -0.000582 |
| 2024-09-15 | 0.001420 | 0.001358 | 0.000215 | 0.000189 |
| 2025-03-15 | 0.001921 | 0.001898 | 0.000201 | 0.000170 |
| 2025-09-15 | 0.022275 | 0.022269 | -0.019318 | -0.019313 |
| 2026-03-15 | 0.016220 | 0.016224 | -0.005255 | -0.005275 |
| 2026-09-15 | 0.002068 | 0.002011 | -0.000584 | -0.000582 |

Base and quote ratios are nearly indistinguishable in this test. Switching the Kline volume basis does not resolve the 2025-09 or 2026-03 residual anomaly.

## Interpretation

1. The five-minute time-label mapping remains stable.
2. The residual anomalies are not explained by choosing base rather than quote volume.
3. The next investigation should focus on the Metrics field's exact aggregation/definition, the affected dates' per-row residual pattern, and any historical schema/producer changes.
4. Do not calibrate or silently correct the Metrics values based on these six dates.

**Conclusion level:** volume-basis mismatch is not a sufficient explanation for the observed residual anomalies.
