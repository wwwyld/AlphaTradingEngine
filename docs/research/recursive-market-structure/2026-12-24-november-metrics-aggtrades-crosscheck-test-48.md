# Round 48 — November 2026 Metrics convention cross-check with aggTrades

Date: 2026-12-24  
Workflow: [GitHub Actions run 51470697921](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470697921)  
Conclusion: success

## Why this test was necessary

Binance public-data Issue #491 reports that the USD-M Metrics `create_time` convention changed on 2026-06-25 and reportedly changed again from 2026-11-16. Its November comment states that 2026-11-15 matched the same-time Kline window, while 2026-11-16 onward matched the Kline window starting five minutes earlier.

Our Round 44 archive sample appeared to show a different result for 2026-11-15. We therefore performed an independent reconstruction from official aggTrades rather than relying only on Kline data.

## Data integrity and method

For 2026-11-15, 2026-11-16 and 2026-11-17, downloaded official:
- USD-M Metrics daily ZIP
- BTCUSDT 5m Kline daily ZIP
- BTCUSDT aggTrades daily ZIP

All 9 ZIPs and their publisher SHA256 checksums passed.

AggTrades were grouped into UTC five-minute buckets. Each trade's `is_buyer_maker=false` quantity was counted as taker buy; `true` quantity as taker sell. The resulting buy/sell ratio was compared with Metrics `sum_taker_long_short_vol_ratio` at offsets -10, -5, 0, +5 and +10 minutes.

Artifact: [round48-november-aggtrades-crosscheck-51470697921](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470697921/artifacts/17721466454)

## Results

| Metrics date | Best offset | Matched 5m buckets | Correlation | Log-ratio MAE |
|---|---:|---:|---:|---:|
| 2026-11-15 | -5 minutes | 287 | 0.999758 | 0.002481 |
| 2026-11-16 | -5 minutes | 287 | 0.999927 | 0.002125 |
| 2026-11-17 | -5 minutes | 287 | 0.999755 | 0.002724 |

For all three dates, same-timestamp matching had correlations around 0.14–0.17 and log-ratio MAE around 0.49–0.55. The independently reconstructed aggTrades therefore agrees with our Round 44 Kline result: the currently downloaded archives for all three dates align at -5 minutes.

## Important conflict with public issue #491

The November 20 comment in Binance public-data Issue #491 reports 2026-11-15 as same-time aligned and 2026-11-16 onward as -5 minutes. Our official archive downloads, publisher checksums, and independent aggTrades reconstruction do not reproduce that 2026-11-15 claim.

This is a real evidence conflict. Possible explanations include archive object replacement after the issue's observation, a difference in the exact source snapshot, or an error in one side's sample procedure. We do not have the historical object checksum from the issue comment to establish which archive version was observed.

## Conclusion and next step

- For the exact official archive objects downloaded and checksum-verified on 2026-12-24, all three November dates align at -5 minutes.
- This does not disprove the reported earlier convention change; it means the historical transition timeline cannot be accepted without revalidating each actual archive object.
- Next, independently audit 2026-06-24/25/26 against aggTrades and compare their publisher checksums. Then build a per-file alignment detector from data, not a hard-coded calendar rule.
- Preserve each ZIP and checksum used for the audit. Never silently overwrite or normalize historical data based only on a community issue.

**Conclusion level:** direct aggTrades cross-check confirms -5 minute alignment in the three currently downloaded November files; the published November 15 exception remains unresolved.
