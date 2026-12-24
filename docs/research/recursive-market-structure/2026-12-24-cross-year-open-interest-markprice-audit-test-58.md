# Round 58 — Cross-year BTCUSDT OI valuation timestamp audit

Date: 2026-12-24  
Workflow: [GitHub Actions run 51474224040](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51474224040)  
Artifact: [round58-cross-year-oi-alignment-51474224040](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51474224040/artifacts/17721113548)

## Objective

Extend Round 57's independent mark-price comparison across 2023–2026. For each current Metrics row, calculate:

`implied_mark_price = sum_open_interest_value / sum_open_interest`

Compare this against the previous 5m mark-price candle close (at row label T) and the same-label 5m candle close (at T+5m).

## Data integrity

12 dates sampled:
- 2023-03-15, 2023-09-15
- 2024-03-15, 2024-09-15
- 2025-03-15, 2025-09-15
- 2026-03-15, 2026-06-24, 2026-06-25, 2026-09-28, 2026-11-15, 2026-11-16

For every date, the official Metrics ZIP and markPriceKlines 5m ZIP were downloaded; all 24 publisher SHA256 checks passed. Each daily file had 288 rows/bars; 287 rows per day were comparable because the previous-day candle was not included in the same-day sample.

## Results

| Date | N | Within 1 bp of mark close at T | Within 5 bp of mark close at T | Median abs log error at T+5m |
|---|---:|---:|---:|---:|
| 2023-03-15 | 287 | 284 | 287 | 0.001446 |
| 2023-09-15 | 287 | 285 | 287 | 0.000438 |
| 2024-03-15 | 287 | 253 | 286 | 0.001854 |
| 2024-09-15 | 287 | 285 | 287 | 0.000423 |
| 2025-03-15 | 287 | 287 | 287 | 0.000475 |
| 2025-09-15 | 287 | 284 | 287 | 0.000494 |
| 2026-03-15 | 287 | 287 | 287 | 0.000467 |
| 2026-06-24 | 287 | 286 | 287 | 0.000788 |
| 2026-06-25 | 287 | 285 | 286 | 0.000757 |
| 2026-09-28 | 287 | 287 | 287 | 0.000679 |
| 2026-11-15 | 287 | 287 | 287 | 0.001147 |
| 2026-11-16 | 287 | 287 | 287 | 0.001060 |
| **Total** | **3444** | **3397 (98.64%)** | **3442 (99.94%)** | — |

Across all 12 dates, the median absolute log error at T was effectively zero (floating-point precision). The T+5m comparison was consistently worse.

## Interpretation

For the currently downloaded BTCUSDT Metrics objects, the implied OI valuation price is aligned with the mark-price close at timestamp T across all four sampled years. This is strong evidence that the current versions' `sum_open_interest` and `sum_open_interest_value` fields refer to the OI valuation at T, rather than T+5m.

This is an indirect cross-check:
- It assumes `sum_open_interest_value / sum_open_interest` is valued using the Binance mark-price series.
- It does not directly call `openInterestHist`.
- It does not certify every symbol, every day, or original pre-republication archive versions.
- It does not establish the earliest time at which the snapshot became publicly available.

The result is consistent with the current official USD-M `openInterestHist` documentation, which labels its timestamp as the period end. It also supports the Round 56 conclusion that the current archive objects may have been normalized during the December re-publication wave.

## Engineering decision

- For current-version BTCUSDT OI fields, a validated row at `create_time=T` may be modeled as an OI snapshot valued at T.
- Keep this field-specific rule separate from taker-flow and trader-ratio timing.
- Keep archive version/provenance and point-in-time availability as separate dimensions.
- Do not retrospectively apply this current-version rule to original archive bytes that are no longer preserved.

**Conclusion level:** strong four-year, 12-day cross-check for current BTCUSDT archive objects; not a universal historical contract.
