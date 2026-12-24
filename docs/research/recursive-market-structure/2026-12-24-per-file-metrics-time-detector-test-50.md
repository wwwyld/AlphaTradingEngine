# Round 50 — Per-file Metrics time-label detection with aggTrades

Date: 2026-12-24  
Workflow: [GitHub Actions run 51471162501](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51471162501)  
Conclusion: success

## Research question

Can the Metrics five-minute window convention be inferred from the actual archive file, rather than assumed from a fixed historical date? This is necessary because public issue #491 reports historical changes that our current checksum-verified archive objects have not reproduced.

## Sample and integrity

13 dates sampled across 2024–2026:
- 2024-03-15, 2024-09-15
- 2025-03-15, 2025-09-15
- 2026-03-15
- 2026-06-24, 2026-06-25, 2026-06-26
- 2026-09-15, 2026-10-20
- 2026-11-15, 2026-11-16, 2026-11-17

For every date, the official Metrics and aggTrades ZIPs and their publisher SHA256 checksum files were downloaded and verified. Each Metrics file had 288 rows, 288 unique timestamps, zero duplicate timestamps and zero off-grid timestamps. Each day reconstructed 288 aggTrades five-minute buckets.

Artifact: [round50-per-file-time-detector-51471162501](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51471162501/artifacts/17721895974)

## Method

Rebuild five-minute taker buy/sell ratios from aggTrades:
- `is_buyer_maker=false`: taker buy quantity
- `is_buyer_maker=true`: taker sell quantity
- Bucket trades by UTC five-minute transaction-time intervals.

For each Metrics row, compare its `sum_taker_long_short_vol_ratio` against independently reconstructed aggTrades buckets at offsets -10, -5, 0, +5 and +10 minutes. Choose the offset with minimum mean absolute log-ratio error (MAE). This is a per-file detector; no date rule is hard-coded.

## Results

All 13 current archive files selected the same offset: **-5 minutes**.

| Date | Best offset | Correlation | Log-ratio MAE |
|---|---:|---:|---:|
| 2024-03-15 | -5m | 0.999470 | 0.003345 |
| 2024-09-15 | -5m | 0.999960 | 0.001568 |
| 2025-03-15 | -5m | 0.999933 | 0.001990 |
| 2025-09-15 | -5m | 0.998837 | 0.022295 |
| 2026-03-15 | -5m | 0.998846 | 0.016236 |
| 2026-06-24 | -5m | 0.999793 | 0.002532 |
| 2026-06-25 | -5m | 0.999708 | 0.002227 |
| 2026-06-26 | -5m | 0.999934 | 0.001590 |
| 2026-09-15 | -5m | 0.999897 | 0.002098 |
| 2026-10-20 | -5m | 0.999650 | 0.002962 |
| 2026-11-15 | -5m | 0.999758 | 0.002481 |
| 2026-11-16 | -5m | 0.999927 | 0.002125 |
| 2026-11-17 | -5m | 0.999755 | 0.002724 |

## Interpretation

1. The currently downloaded, checksum-verified archive objects consistently align Metrics label `T` with aggTrades bucket `[T-5m,T)` across all 13 sampled dates.
2. This includes 2026-06-25 and later dates, contradicting the convention timeline described in public issue #491.
3. The issue may describe an earlier archive object version that was later replaced/reprocessed, but the issue does not provide enough historical ZIP checksums to prove that explanation.
4. Two dates (2025-09-15 and 2026-03-15) have larger residual MAE despite very high correlation. The time mapping is clear, but exact numeric equivalence still needs residual investigation.

## Engineering decision

- Do not hard-code the public issue's date boundaries into the data loader.
- Preserve original `create_time`, archive filename, publisher checksum, retrieval time and detected offset.
- Run the per-file detector during ingestion. If the winning offset is ambiguous, correlation/MAE is weak, or multiple offsets tie, quarantine that file instead of silently aligning it.
- Do not rewrite source timestamps. Store a separate normalized window-start/window-end field only after a file passes validation.

**Conclusion level:** strong evidence that the 13 current archive objects use end-labeled five-minute flow windows. This is not proof that all historical archive versions used that convention.


## Post-audit qualification added in Round 56 (2026-12-24)
The results above describe the exact archive objects downloaded on 2026-12-24 only. They do not establish the original historical object contents or a convention that was stable throughout the date range. Public Issue #491 records earlier start-labeled observations for 2026-06-25 through 2026-11-15 and a flip back on 2026-11-16. Public Issue #558 reports a December 2026 re-publication wave. Our current HTTP Last-Modified headers show the sampled 2026-06-23–26 objects were updated on 2026-12-11/12 and 2026-11-14/15 objects on 2026-12-22. Therefore the current objects may have been replaced/reprocessed since those earlier observations. See [Round 56 correction](2026-12-24-metrics-archive-republication-temporal-contract-correction-test-56.md). Do not apply this report's -5m observation retrospectively to earlier archive versions.
