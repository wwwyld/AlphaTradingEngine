# G29 archive-to-REST reconciliation — blocked by runner region

Date: 2026-12-24
Workflow: [51616593108](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51616593108)
Artifact: `g29-archive-rest-reconciliation-51616593108` (ID 17780837490)

## Result

<badge>NOT VALIDATED</badge>

The runner successfully downloaded the Binance Vision Metrics daily archive for 2026-12-15 and verified its publisher checksum. The archive contained 288 timestamped BTCUSDT 5-minute rows.

The first official USDⓈ-M Futures REST request (`globalLongShortAccountRatio`) returned HTTP 451 from the GitHub-hosted runner region. The audit therefore stopped before any row-level REST/archive value comparison. No field mapping or timestamp alignment is marked PASS.

This is a geographic/service-access restriction, not evidence that the archive fields are wrong. The workflow itself completed successfully because it correctly recorded a blocked state; the JSON result explicitly has:
- `status = blocked_by_region`
- `all_selected_dates_pass = false`
- `all_three_metrics_pass = false`

## What this does and does not establish

- Established: the selected 2026-12-15 archive downloaded and passed the publisher checksum.
- Not established: archive-to-REST field mapping, timestamp equivalence, historical earliest-public-availability, or PIT eligibility.
- Not established: the same field mapping across 2024, 2025, and 2026.

## Next valid path

Run the exact reconciliation script from a network location where the official Binance REST API is legitimately accessible, or obtain a separately timestamped official REST capture with verifiable provenance. Do not route around regional restrictions or infer a successful match from archive field names alone.

Until this gate passes, G29 remains disabled and C-group backtesting remains blocked.


## Additional constraint from official API documentation

The current USDⓈ-M REST endpoints for these ratio series expose only the latest 30 days. The two top-trader endpoints require an API key. The endpoint timestamp is the measurement-period end time. Therefore, even if the recent REST comparison were run from an accessible region, it could only validate recent archive-to-endpoint field semantics; it cannot provide row-level REST ground truth for the full 2024–2026 archive or prove historical earliest availability.

Official documentation: https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data

The gate is now explicitly split into:
1. Recent-window archive/REST field mapping validation (subject to regional/API-key access).
2. Historical archive schema continuity and period-end timestamp semantics.
3. Independent historical publication-time evidence. Without item 3, historical PIT use remains prohibited.
