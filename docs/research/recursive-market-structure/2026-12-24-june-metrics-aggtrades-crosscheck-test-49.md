# Round 49 — June 2026 Metrics transition cross-check with aggTrades

Date: 2026-12-24  
Corrected workflow: [GitHub Actions run 51470974860](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470974860)  
Conclusion: success

## Purpose

The public Binance data repository issue #491 reports a Metrics timestamp convention switch on 2026-06-25. Its description says 2026-06-24 uses end-labeled flow windows `[T-5m,T)`, while 2026-06-25 onward uses start-labeled windows `[T,T+5m)`.

Round 45/48 results from the currently downloaded archive objects did not reproduce that reported switch. This round independently reconstructs flow from aggTrades around the reported transition boundary.

## Data integrity

Downloaded for 2026-06-24, 2026-06-25 and 2026-06-26:
- Metrics daily archive
- BTCUSDT 5m Kline archive
- BTCUSDT aggTrades daily archive

All 9 official ZIP files and their publisher SHA256 checksums passed.

Artifact: [round49-june-transition-aggtrades-51470974860](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51470974860/artifacts/17719289268)

## Method

AggTrades were bucketed by UTC five-minute transaction-time intervals. `is_buyer_maker=false` quantity was treated as taker buy; `true` quantity as taker sell. The reconstructed buy/sell ratio was compared with Metrics `sum_taker_long_short_vol_ratio` across offsets -10, -5, 0, +5 and +10 minutes.

## Results

| Metrics date | Best offset | Matched buckets | Correlation | Log-ratio MAE |
|---|---:|---:|---:|---:|
| 2026-06-24 | -5 minutes | 287 | 0.999793 | 0.002532 |
| 2026-06-25 | -5 minutes | 287 | 0.999708 | 0.002227 |
| 2026-06-26 | -5 minutes | 287 | 0.999934 | 0.001590 |

For all three dates, same-timestamp matching correlations were only about 0.044–0.160 and MAE about 0.423–0.458.

## Conflict with Issue #491

The current, checksum-verified archive objects for 2026-06-25 and 2026-06-26 align to the preceding aggTrades bucket, not the following bucket described in Issue #491. Combined with Round 48, the current downloaded 2026-11-15/16/17 objects also all align at -5 minutes.

This conflicts with the issue's reported historical convention timeline. The issue does not provide the historical ZIP SHA256 values for all transition dates, so we cannot prove whether Binance later replaced/reprocessed those archive objects or whether the issue's sample procedure differed. We should not present either interpretation as a confirmed vendor-wide rule.

The first Round 49 workflow attempt completed with a false-positive shell success because the copied script still pointed to the Round 48 temporary directory. That output is discarded. The path was corrected, and this report uses only the second run (51470974860), whose analysis step completed and produced the above results.

## Conclusion and next step

1. The exact current archive objects downloaded on 2026-12-24 align at -5 minutes on all three June dates.
2. The publicly reported June 25 transition is not reproduced by these current objects.
3. A fixed date-based correction is unsafe. Build a per-file detector using independent aggTrades and Kline evidence; preserve original timestamps and original ZIP/checksum.
4. Extend the audit to more dates and inspect archive object checksum history or publisher corrections if available.

**Conclusion level:** direct aggTrades evidence for the current June archive objects; historical timeline conflict remains unresolved.
