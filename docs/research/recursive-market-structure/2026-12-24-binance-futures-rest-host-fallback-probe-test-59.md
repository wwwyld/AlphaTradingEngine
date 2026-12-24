# Round 59 — Binance Futures REST alternate-host connectivity probe

Date: 2026-12-24  
Workflow: [GitHub Actions run 51474428240](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51474428240)

## Objective

Determine whether the Round 52 HTTP 451 failure can be bypassed by trying alternate Binance Futures API hostnames, without using third-party proxies or changing data sources.

## Probe

Four public market-data endpoints were requested:
- `openInterestHist`
- `globalLongShortAccountRatio`
- `topLongShortPositionRatio`
- `takerlongshortRatio`

Hosts:
- `fapi.binance.com`
- `fapi1.binance.com`
- `fapi2.binance.com`
- `fapi3.binance.com`

All requests used the same BTCUSDT 5m query and no account-specific data.

## Results

| Host | Result | Interpretation |
|---|---|---|
| `fapi.binance.com` | HTTP 451 for all four endpoints | Explicit restricted-location response |
| `fapi1.binance.com` | HTTP 202, empty HTML body | No API payload |
| `fapi2.binance.com` | HTTP 202, empty HTML body | No API payload |
| `fapi3.binance.com` | HTTP 202, empty HTML body | No API payload |

The 451 response body explicitly says service is unavailable from a restricted location under Binance eligibility terms. The alternate hosts did not return JSON and cannot be treated as successful API fallbacks.

## Conclusion

The GitHub Actions environment cannot currently retrieve the USD-M Futures history endpoints. No field mapping or timestamp comparison was produced. Do not treat HTTP 202 with an empty HTML body as success, and do not use an unofficial proxy to silently transform the source.

## Next research path

- Continue validating current OI snapshots with official mark-price archives (Rounds 57–58).
- Keep the four ratio fields' exact archive-to-endpoint mapping and point-in-time availability unverified until an authorized environment can access the official endpoints.
- If a user-controlled eligible environment later supplies raw responses, store the exact request URL, retrieval UTC, response headers/body and SHA256, then compare all six fields against the archived rows.

**Conclusion level:** access limitation confirmed across the tested hostnames; no REST data obtained.
