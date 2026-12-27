# Round 61 — Long/short ratio field semantics and validation boundary

Date: 2026-12-24  
Status: documentation audit; archive-to-endpoint mappings remain hypotheses

## Purpose

Resolve what the three unverified USD-M Metrics columns are intended to measure, and separate endpoint semantics from proof that a particular archive column is an exact representation of that endpoint.

## Official endpoint definitions

The current Binance USDⓈ-M Futures REST Market Data documentation defines:

| Metrics archive column | Candidate REST endpoint field | Official population / measure | Documentation timestamp |
|---|---|---|---|
| count_toptrader_long_short_ratio | topLongShortAccountRatio.longShortRatio | Net-long account count versus net-short account count among top traders, defined as the top 20% of users by margin balance; each account counted once | End of period |
| sum_toptrader_long_short_ratio | topLongShortPositionRatio.longShortRatio | Net-long position amount versus net-short position amount among the same top-trader population | End of period |
| count_long_short_ratio | globalLongShortAccountRatio.longShortRatio | Net-long account count versus net-short account count among all traders | End of period |

Official documentation:
- Market Data endpoint catalogue: https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data
- Top trader account ratio definition: https://developers.binance.com/docs/derivatives/usds-margined-futures/market-data/rest-api/Top-Long-Short-Account-Ratio
- Public data schema example and original column names: https://github.com/binance/binance-public-data/issues/211

The endpoint docs describe the timestamp field as the period end. The top-trader account and position endpoints define top traders by the highest margin-balance cohort (top 20%), not by trade volume or number of trades. The global endpoint covers all traders.

## Interpretation cautions

1. **Account ratio is not position ratio.** Account counts weight each qualifying account once. Position ratio weights position amount. A small number of large positions can make the two measures point in different directions.
2. **A ratio above 1 is not a percentage.** It indicates the numerator side exceeds the denominator side. Do not treat longShortRatio itself as a long-account percentage.
3. **The three archive mappings remain candidates.** The names count_toptrader, sum_toptrader, and count_long_short strongly suggest the endpoint families above, but a name-based mapping is not a byte-for-byte archive-to-REST match.
4. **Population membership can change.** The top 20% cohort is defined by margin balance; it should not be treated as a fixed panel of identifiable traders.
5. **These are positioning summaries, not direct order flow.** They do not reveal when positions were opened, whether they are hedged elsewhere, or whether a participant is about to close.
6. **No psychology label is justified.** These columns can describe aggregate positioning asymmetry. They do not directly measure fear, greed, conviction, or intent.

## What is and is not validated

### Validated from official documentation

- The three endpoint families have distinct populations and weighting units.
- The two top-trader endpoints refer to the top 20% by margin balance.
- The account endpoints count accounts; the position endpoint aggregates position amount.
- The documented REST timestamp is period end.
- The endpoints expose only the latest 30 days, limiting direct historical reconciliation.

### Not validated

- Exact one-to-one mapping from each CSV column to its candidate REST response field.
- Whether the archive's create_time for these three fields consistently labels the same period-end instant across every historical object version.
- Earliest public availability time for each observation.
- Whether historical republication changed these three values or their time labels.
- Whether the candidate mapping remains identical for every symbol and every historical period.

Previous environment probes returned HTTP 451 from fapi.binance.com and empty HTTP 202 HTML from fapi1/2/3.binance.com. These are failed retrievals, not successful API observations. No direct REST values were used in this round.

## Required validation protocol

1. Obtain a permitted, successful REST response for BTCUSDT at 5m granularity from an official endpoint.
2. Preserve the raw JSON response, request URL and parameters, response headers, retrieval timestamp, and SHA256.
3. Download the matching official daily Metrics archive object and its publisher checksum; preserve the exact bytes and object metadata.
4. Compare each candidate field against REST longShortRatio under candidate timestamp alignments, including exact period-end alignment and adjacent 5-minute offsets. Do not select an offset solely because it maximizes correlation; inspect row-level exact/rounded agreement and boundary behavior.
5. Repeat on multiple dates, including month boundaries and dates surrounding archive republication / timestamp-regime changes.
6. Record archive object version and retrieval time separately from the market observation timestamp.
7. Until the mapping and availability contract pass, keep these fields excluded from strict point-in-time model features. A delayed sensitivity may be reported separately, never silently substituted for true availability.

## Research decision

The semantic distinction is now clear enough to design the correct validation, but the archive mappings and historical temporal contract are **still unverified**. No model feature should be enabled from this round.

The next useful gate is not another correlation against price. It is a successful official REST-to-archive row-level reconciliation with immutable raw evidence. If the execution environment continues to block the official API, record the blocker and seek a compliant environment or documented user-supplied official response; do not use unofficial proxies or fabricate a substitute validation.

## Sources

- Binance USDⓈ-M Futures REST Market Data documentation: https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data
- Binance public-data issue #211, showing the original Metrics column schema: https://github.com/binance/binance-public-data/issues/211
- Binance public-data issue #491, reported historical Metrics timestamp-label changes: https://github.com/binance/binance-public-data/issues/491
- Binance public-data issue #558, reported historical Metrics archive republication: https://github.com/binance/binance-public-data/issues/558


## Addendum — live official global-account endpoint probe

A direct read of the official public USDⓈ-M endpoint succeeded through the web retrieval path:

GET https://fapi.binance.com/futures/data/globalLongShortAccountRatio?symbol=BTCUSDT&period=5m&limit=5

The response returned five consecutive 5-minute records with timestamps:
- 2026-12-24 04:05 UTC
- 2026-12-24 04:10 UTC
- 2026-12-24 04:15 UTC
- 2026-12-24 04:20 UTC
- 2026-12-24 04:25 UTC

For the first returned row, longAccount=0.7111, shortAccount=0.2889, and longShortRatio=2.4614; the displayed components sum to 1 and their quotient rounds to the reported ratio. This is a live endpoint response and an internal arithmetic consistency check, not an archive-column reconciliation.

The same direct retrieval attempt did not return accessible responses for topLongShortAccountRatio or topLongShortPositionRatio. The official documentation states those top-trader endpoints require an API key. No key or private credential was supplied or used.

This narrows the validation path:
- Global account ratio: public live endpoint is reachable in this retrieval path; historical query and archive matching are still pending.
- Top-trader account and position ratios: documented endpoint semantics are known, but direct response validation requires an authorized API-key context.
- All three archive mappings and earliest public availability remain unverified.

Source response inspected: https://fapi.binance.com/futures/data/globalLongShortAccountRatio?symbol=BTCUSDT&period=5m&limit=5
