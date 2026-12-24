# Round 46 — Metrics/Kline aligned ratio residual diagnostics

Date: 2026-12-24  
Workflow: [GitHub Actions run 51470246062](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470246062)  
Conclusion: success

## Purpose

Round 45 replicated the -5 minute Kline timestamp offset in six dates across 2024–2026. Correlation was extremely high, but two dates had visibly larger log-ratio MAE. This round inspects the residual distribution instead of treating correlation as proof of numerical identity.

## Data

The same six dates were downloaded again from Binance official USD-M archive. All 12 ZIPs and corresponding SHA256 checksums passed. Each date has 287 aligned pairs after applying `Kline open_time = Metrics create_time - 5 minutes`.

Artifact: [round46-alignment-residuals-51470246062](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470246062/artifacts/17720276791)

## Results

Residual is defined as `log(Metrics ratio) - log(Kline base-asset taker buy/sell ratio)`.

| Date | Mean log bias | Median log bias | Absolute error P95 | Max absolute error | Regression slope |
|---|---:|---:|---:|---:|---:|
| 2024-03-15 | -0.000375 | 0.000116 | 0.011861 | 0.158246 | 1.00042 |
| 2024-09-15 | 0.000215 | 0.000015 | 0.006880 | 0.054297 | 0.99922 |
| 2025-03-15 | 0.000201 | 0.000021 | 0.009020 | 0.106485 | 1.00076 |
| 2025-09-15 | -0.019318 | -0.013844 | 0.063005 | 0.259189 | 1.01557 |
| 2026-03-15 | -0.005255 | -0.001685 | 0.053313 | 0.179837 | 1.00835 |
| 2026-09-15 | -0.000584 | -0.000025 | 0.008461 | 0.066904 | 0.99997 |

## Interpretation

- Four of six dates have near-zero average log bias and slopes close to 1.
- 2025-09-15 has a clear negative bias: the Metrics ratio is lower than the Kline-derived base-volume ratio on average; its regression slope is also above 1.
- 2026-03-15 shows a smaller negative bias and wider tail residuals.
- Therefore, a near-1 correlation does not guarantee interchangeable values. The time alignment is strong, but the exact ratio construction may vary or the chosen Kline denominator/numerator may not match the Metrics field's calculation basis.

## Next check

Compare the Metrics ratio against both Kline base-asset and quote-asset taker buy/sell ratios on the same aligned windows. If quote-volume ratios reduce the outlier residuals, that will point to a volume-basis mismatch rather than a time-label problem. Do not normalize away or calibrate these residuals before identifying their source.

**Conclusion level:** five-minute alignment remains supported; exact ratio equivalence is not yet established.
