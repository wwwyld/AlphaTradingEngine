# Round 60 — USD-M Metrics field-level temporal contract v0.1

Date: 2026-12-24  
Status: research contract; not a claim of Binance-authoritative schema

## Purpose

Prevent five-minute look-ahead leakage and historical archive-revision leakage when integrating USD-M Metrics into the recursive market-state research. A single CSV row's create_time must not be assumed to mean the same thing for all six columns, and the current object version must not be confused with the original historical object.

## Field-level evidence matrix

| CSV field | Candidate REST endpoint/field | Current BTCUSDT evidence | Historical/version caveat | Status |
|---|---|---|---|---|
| sum_open_interest | openInterestHist.sumOpenInterest | create_time=T valuation aligns with mark-price close at T across 12 dates, 2023–2026 | Issue #491 reports an older mid-2026 archive version aligned at T+5m; current sampled files were republished | Strong current-version evidence, not all symbols |
| sum_open_interest_value | openInterestHist.sumOpenInterestValue | Value/quantity implied price aligns with mark-price close at T | Same versioning caveat; REST direct comparison blocked | Strong current-version valuation-time evidence |
| count_toptrader_long_short_ratio | Candidate: topLongShortAccountRatio.longShortRatio | No direct field-level comparison yet | Endpoint docs say period end; exact archive mapping/population not confirmed | Unverified |
| sum_toptrader_long_short_ratio | Candidate: topLongShortPositionRatio.longShortRatio | No direct field-level comparison yet | Endpoint docs say period end; exact archive mapping/weighting not confirmed | Unverified |
| count_long_short_ratio | Candidate: globalLongShortAccountRatio.longShortRatio | No direct field-level comparison yet | Endpoint docs say period end; exact archive mapping/population not confirmed | Unverified |
| sum_taker_long_short_vol_ratio | Candidate: takerlongshortRatio.buySellRatio | Current 13 sampled archive objects match aggTrades window [T-5m,T) | Issue #491 records older object versions from 2026-06-25 to 2026-11-15 matching [T,T+5m); sampled June and Nov files were republished in December | Strong current-version evidence, version-dependent historical convention |

Candidate mappings are inferred from names and public endpoint structure. They are not fully certified until exact archive-to-REST response matching is performed.

## Four distinct time dimensions

Every feature record must keep these clocks separate:

1. **Observation time** — instant at which a snapshot describes the market.
2. **Aggregation interval** — window_start and window_end for flow/window statistics.
3. **Public availability time** — earliest time the value could actually have been obtained by a strategy using the relevant API/archive.
4. **Object version time** — archive Last-Modified, ETag, publisher checksum, and local retrieval time.

create_time alone does not encode all four.

## Proposed normalized storage record

```text
symbol
field_name
value
raw_create_time
observation_at_utc        nullable
window_start_utc          nullable
window_end_utc            nullable
available_at_utc          nullable
source_uri
archive_day
object_last_modified_utc
object_etag
publisher_sha256
local_sha256
retrieved_at_utc
semantic_rule_id
semantic_validation_status
```

The six columns should become six field-level records sharing a source-row identifier, not one row-wide timestamp assumption.

## Ingestion and backtest rules

1. Download raw archive bytes and publisher checksum; verify SHA256 before parsing.
2. Save every object version immutably. A later ETag/SHA256 creates a new version; never overwrite the old version.
3. Parse raw create_time unchanged.
4. Run per-field validators. For taker ratio, reconstruct the 5m buy/sell ratio from aggTrades and compare candidate offsets. For OI, compare implied valuation price against official mark-price data and, where available, REST.
5. Assign temporal semantics only to fields that pass validation for that object version.
6. If the version or earliest availability time is unknown, do not use the value in a strict point-in-time backtest. Either exclude it or run a clearly labeled conservative delayed-availability sensitivity.
7. Select the archive object version that was actually available by the simulated decision time, not the latest file currently hosted.
8. Never shift the raw timestamp in-place. Store normalized temporal boundaries in separate columns.

## Current evidence boundaries

- Current OI timing is strongly supported for BTCUSDT across 12 sampled dates (Rounds 57–58); not every symbol/date.
- Current taker-flow timing is supported for 13 sampled archive objects (Rounds 50, 53); earlier archive versions had a different convention according to Issue #491.
- The three trader/account ratio columns remain unverified at field level.
- Binance Futures REST requests from the GitHub runner are blocked (HTTP 451 on the primary host; alternate hosts returned empty HTTP 202 HTML). No direct API comparison was obtained.
- The December 2026 historical republication is evidenced by current Last-Modified headers and public Issue #558, but old pre-republication object bytes/checksums are not preserved in this study.

## Decision

**No universal Metrics timestamp shift will be implemented.** Use field-specific, object-version-specific semantics, and keep unverified fields out of point-in-time features until their meaning and availability are established.
