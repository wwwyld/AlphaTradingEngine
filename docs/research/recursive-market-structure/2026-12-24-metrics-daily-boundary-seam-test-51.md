# Round 51 — Metrics daily archive boundary seam audit

Date: 2026-12-24  
Workflow: [GitHub Actions run 51472282449](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51472282449)  
Conclusion: success

## Question

After Round 50 showed that current archive values align with the preceding five-minute aggTrades bucket, inspect adjacent daily files to understand how the daily partition behaves at midnight. In particular:
- Do adjacent files contain duplicate `create_time` labels?
- Does the next day's first row represent the preceding day's final five-minute bucket or the next day's first bucket?

## Data integrity

Four adjacent-day pairs were tested:
- 2026-06-24 / 2026-06-25
- 2026-06-25 / 2026-06-26
- 2026-11-15 / 2026-11-16
- 2026-11-16 / 2026-11-17

For all six dates, the Metrics and aggTrades ZIP files and publisher SHA256 checksums passed.

Artifact: [round51-daily-seam-audit-51472282449](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51472282449/artifacts/17720528217)

## Results

All tested daily Metrics files had 288 rows and label ranges from that date's 00:00:00 through 23:55:00. No timestamp labels overlapped between adjacent daily files.

At each seam:
- The previous day's final row at 23:55 matched the aggTrades bucket beginning at 23:50.
- The next day's first row at 00:00 matched the aggTrades bucket beginning at the previous day's 23:55.
- The next day's first row did not match the aggTrades bucket beginning at 00:00.

| Boundary | Next-day 00:00 Metrics ratio | Previous-day 23:55 aggTrades ratio | Same-label 00:00 aggTrades ratio |
|---|---:|---:|---:|
| Jun 24 → Jun 25 | 1.176914 | 1.176864 | 1.036878 |
| Jun 25 → Jun 26 | 1.217995 | 1.218244 | 1.833956 |
| Nov 15 → Nov 16 | 1.119005 | 1.119098 | 0.766517 |
| Nov 16 → Nov 17 | 1.157561 | 1.157574 | 0.797019 |

The four next-day first rows all closely match the preceding day's final aggTrades five-minute bucket.

## Interpretation

For the current downloaded archive objects, the evidence supports this interpretation:

`create_time = T` labels the taker-flow window `[T-5m, T)`.

The daily file partition is by the timestamp label:
- A file for date D begins at D 00:00, which represents the final five-minute flow bucket of D-1.
- It ends at D 23:55, which represents the 23:50–23:55 bucket of D.
- The final 23:55–00:00 bucket is stored as the next day's 00:00 row.

Thus, the current files have no duplicate timestamp labels across adjacent days, but their first row's flow content belongs to the previous calendar date. This is consistent with end-of-period timestamp semantics, even though the file's timestamp range itself is 00:00–23:55.

## Engineering implications

1. Never interpret the date in the filename as proof that every row's underlying observation window lies inside that calendar day.
2. Treat the current `create_time` as the end of the five-minute taker-flow window only after the per-file validation passes.
3. Normalize to an explicit interval pair: `window_start = create_time - 5m`, `window_end = create_time`. Keep the original label unchanged.
4. When building features available at decision time T, only expose the row after its window has ended at T. Do not shift it forward and accidentally introduce look-ahead.
5. Keep archive-version/checksum metadata. This describes the currently downloaded objects and does not establish what older versions contained.

**Conclusion level:** independently verified midnight seam behavior for four adjacent-day pairs in the current archive objects.


## Post-audit qualification added in Round 56 (2026-12-24)
The results above describe the exact archive objects downloaded on 2026-12-24 only. They do not establish the original historical object contents or a convention that was stable throughout the date range. Public Issue #491 records earlier start-labeled observations for 2026-06-25 through 2026-11-15 and a flip back on 2026-11-16. Public Issue #558 reports a December 2026 re-publication wave. Our current HTTP Last-Modified headers show the sampled 2026-06-23–26 objects were updated on 2026-12-11/12 and 2026-11-14/15 objects on 2026-12-22. Therefore the current objects may have been replaced/reprocessed since those earlier observations. See [Round 56 correction](2026-12-24-metrics-archive-republication-temporal-contract-correction-test-56.md). Do not apply this report's -5m observation retrospectively to earlier archive versions.
