# Round 56 — Historical Metrics archive republication and temporal-contract correction

Date: 2026-12-24  
Related runs:
- [Round 53: current archive revision and six-field seams](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51473216863)
- [Round 54: HTTP object provenance](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51473532933)
- [Round 55: monthly archive republication sample](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51473679717)
- Public discussions: [Binance issue #491](https://github.com/binance/binance-public-data/issues/491), [#509](https://github.com/binance/binance-public-data/issues/509), [#513](https://github.com/binance/binance-public-data/issues/513), [#558](https://github.com/binance/binance-public-data/issues/558)

## 1. Why the previous conclusion needed correction

Rounds 50 and 51 measured the bytes downloaded on 2026-12-24. They did not preserve or identify the versions that were publicly available when the sampled dates first appeared. The resulting 13/13 end-labeled taker-flow matches are valid for those current objects, but must not be generalized into a stable historical convention.

Issue #491 records two historical transitions:
- 2026-06-25: end-label → start-label.
- 2026-11-16: start-label → end-label.

Its 2026-11-20 follow-up says the 2026-11-16 00:00 row was byte-identical to the 2026-11-15 23:55 row in the then-current archive, indicating the same bucket was labeled twice.

Issue #558 reports a broad December 2026 re-publication of historical USD-M Metrics archives. This is directly relevant to interpreting our current files.

## 2. Round 53 — current objects rechecked

Eight dates were downloaded: 2026-06-23–26 and 2026-11-14–17. All Metrics and aggTrades archives passed publisher SHA256 checksums.

For all eight current Metrics files, the independently reconstructed aggTrades taker buy/sell ratio selected offset **-5 minutes**:
- 2026-06-23: corr 0.999726
- 2026-06-24: corr 0.999792
- 2026-06-25: corr 0.999708
- 2026-06-26: corr 0.999934
- 2026-11-14: corr 0.997950
- 2026-11-15: corr 0.999759
- 2026-11-16: corr 0.999927
- 2026-11-17: corr 0.999755

The six-field adjacent-day comparison covered six seams (three in June and three in November). In every seam, **0 of 6 fields** were exactly equal between the previous file's 23:55 row and the next file's 00:00 row.

This differs from the duplicate-bucket observation recorded in Issue #491 for the archive state observed on 2026-11-20. It does not disprove that historical observation; the current files may be different object versions.

Artifact: [round53-archive-revision-audit-51473216863](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51473216863/artifacts/17720459146)

## 3. Round 54 — direct HTTP provenance

For the eight files, HTTP 200 was received and every downloaded SHA256 matched the publisher's checksum. Current Last-Modified headers:

| Archive date | Last-Modified UTC |
|---|---|
| 2026-06-23 | 2026-12-11 22:51:38 |
| 2026-06-24 | 2026-12-11 23:17:09 |
| 2026-06-25 | 2026-12-11 23:57:12 |
| 2026-06-26 | 2026-12-12 00:35:43 |
| 2026-11-14 | 2026-12-22 14:59:00 |
| 2026-11-15 | 2026-12-22 15:25:51 |
| 2026-11-16 | 2026-11-17 07:48:39 |
| 2026-11-17 | 2026-11-18 06:58:07 |

The June 23–26 objects and November 14–15 objects were last modified in December, while November 16–17 retained November Last-Modified dates. This is strong evidence that the current June 25 and November 15 objects are not necessarily the same versions examined in the earlier Issue #491 observations.

Artifact: [round54-http-provenance-51473532933](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51473532933)

## 4. Round 55 — monthly re-publication sample

Twenty-four monthly BTCUSDT Metrics objects were downloaded for 2025-01 through 2026-12 (one date per month). All 24 publisher SHA256 checks passed.

The 23 historical samples from 2025-01 through 2026-11 had Last-Modified dates between 2026-11-26 and 2026-12-22. The 2026-12-15 sample had Last-Modified 2026-12-16, consistent with normal next-day publication.

This monthly sample shows that the December update wave reached at least:
- the sampled 2025 files;
- sampled 2026 files through November.

It is consistent with Issue #558's report of a staged historical re-publication. It does not prove every day or symbol was replaced, nor does Last-Modified alone prove the contents changed. Current ETags and SHA256 values are recorded in the artifact.

Artifact: [round55-monthly-republication-51473679717](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51473679717/artifacts/17722775733)

## 5. Important additional finding — temporal semantics are field-specific

The current Binance USD-M REST documentation does not define one common timestamp convention for every endpoint:
- `openInterestHist`: `timestamp` is documented as period end.
- `globalLongShortAccountRatio`: period end.
- `topLongShortAccountRatio`: period end.
- `topLongShortPositionRatio`: period end.
- `takerlongshortRatio`: period start.

Sources: official Binance documentation sections for [open interest](https://developers.binance.info/zh-CN/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data), [global ratio](https://developers.binance.info/zh-CN/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data), [top trader account/position ratios](https://developers.binance.info/zh-CN/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data), and [taker buy/sell ratio](https://developers.binance.info/zh-CN/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data).

The CSV-to-endpoint mappings are plausible from field names but not yet fully certified by direct REST comparisons. Round 52's GitHub runner received HTTP 451 from `fapi.binance.com`; it yielded no API comparison. Issue #509 also reports cross-symbol examples where archive OI rows at 23:55 match REST open-interest timestamp 00:00. This reinforces that one archive row's `create_time` must not automatically be applied to all six columns.

## 6. Corrected engineering decision

1. Treat every downloaded archive as an immutable object version identified by URL, retrieval UTC time, HTTP Last-Modified, ETag, publisher checksum and local SHA256.
2. Never overwrite a preserved historical copy when a later download differs.
3. Store temporal semantics per field and per object version, not as one global `create_time` rule.
4. Separate at least four clocks: observation/snapshot time, aggregation-window start/end, earliest public API availability, and archive publication/republication time.
5. Do not infer point-in-time availability from `create_time` or from the date embedded in the ZIP filename.
6. A backtest must use only a version demonstrably available by the simulated decision time. If that cannot be established, exclude the feature or run a conservative delayed-availability sensitivity test.
7. Do not normalize timestamps until field-specific validation passes. Preserve raw values and raw timestamps.

## 7. Remaining unknowns

- No original pre-republication SHA256 or archived bytes are available for the sampled 2026-06-25 and 2026-11-15 objects.
- We cannot yet quantify which metric values changed in the re-publication wave.
- The exact historical effective dates and per-field archive-to-REST mapping remain unconfirmed.
- Binance has not replied to the public clarification issues #491, #509, #513 or #558 at the time of this audit.

**Conclusion:** the December 2026 re-publication explains why our current archive snapshots disagree with earlier public observations. Historical research must become version-aware and field-aware before these Metrics features can be used in a point-in-time state-transition model.


## Later validation added after Round 56
- Round 57 compared current BTCUSDT OI implied valuation price with mark-price Kline closes for five dates; the close at label T was consistently the better match.
- Round 58 expanded this to 12 dates across 2023–2026 and 3,444 comparable observations: 3,397 (98.64%) within 1 bp and 3,442 (99.94%) within 5 bp of mark-price close at T. This strongly supports current-version OI valuation time T, but not all six fields or API availability time. See [Round 58](2026-12-24-cross-year-open-interest-markprice-audit-test-58.md).
- Round 59 tried fapi.binance.com plus fapi1/2/3. The primary host returned 451 restricted-location responses; alternate hosts returned HTTP 202 with empty HTML. No REST data were obtained. See [Round 59](2026-12-24-binance-futures-rest-host-fallback-probe-test-59.md).
