# Round 52 — Six-field Metrics/REST semantics audit (blocked)

Date: 2026-12-24  
Corrected workflow run: [51472654591](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51472654591)  
Status: blocked by upstream HTTP 451; no field comparison results

## Objective

Verify whether all six current USD-M Metrics fields align with their corresponding official Futures REST history endpoints at the same `timestamp`:
- `sum_open_interest` ↔ `openInterestHist.sumOpenInterest`
- `sum_open_interest_value` ↔ `openInterestHist.sumOpenInterestValue`
- `count_toptrader_long_short_ratio` ↔ `topLongShortAccountRatio.longShortRatio`
- `sum_toptrader_long_short_ratio` ↔ `topLongShortPositionRatio.longShortRatio`
- `count_long_short_ratio` ↔ `globalLongShortAccountRatio.longShortRatio`
- `sum_taker_long_short_vol_ratio` ↔ `takerlongshortRatio.buySellRatio`

Sample archive: BTCUSDT Metrics for 2026-12-20. The archive and publisher checksum downloaded and passed SHA256 verification.

## What happened

The GitHub Actions runner received HTTP 451 when the script attempted to call the official REST history API at `fapi.binance.com`. No REST payload was obtained, so none of the six field mappings or timestamp offsets could be measured.

The first workflow version used a shell pipeline without `pipefail`; it incorrectly reported success because `tee` returned zero after Python failed. The workflow was corrected to use `set -euo pipefail`. The corrected run now fails visibly instead of masking the upstream HTTP error.

## Conclusion

- This round provides **no evidence** for or against the six-field REST mapping.
- Do not infer that all six fields share the taker-ratio timestamp behavior solely from the taker-ratio/aggTrades result.
- The current official REST documentation describes Futures market-data `timestamp` values as period end times, but direct endpoint comparison remains blocked in this runner environment.
- Binance public-data Issue #513 independently requests authoritative definitions and archive-to-API mappings for these fields; the public issue itself is not an authoritative answer.

## Next step

Use an execution environment that can access Binance Futures public REST endpoints, or obtain a publisher-provided sample response with its retrieval timestamp. Preserve raw Metrics rows and REST responses, then compare all six fields at offsets -5m/0/+5m. Until then, keep the other five fields' exact temporal semantics marked unverified.

**Conclusion level:** blocked; no comparison results. This is recorded as an infrastructure/access limitation, not a successful data validation.
