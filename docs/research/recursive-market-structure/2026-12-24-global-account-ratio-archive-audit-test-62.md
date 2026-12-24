# Round 62 — Global long/short account ratio archive audit

Date: 2026-12-24  
Status: official archive object validated; direct historical REST reconciliation blocked in GitHub Actions

## Objective

Test the candidate mapping:

- Metrics archive `count_long_short_ratio`
- REST endpoint `/futures/data/globalLongShortAccountRatio`
- REST response field `longShortRatio`

This round separates three questions:
1. Is the downloaded archive object intact and structurally sound?
2. Does the live public REST response internally satisfy its documented ratio arithmetic?
3. Can the archive values be matched row-by-row to historical REST values?

Only the first two received evidence in this round. The third did not.

## Data acquisition

GitHub Actions workflow:
- `.github/workflows/round62-global-ratio-reconciliation.yml`

Audit script:
- `tools/research/global_ratio_archive_reconciliation62.py`

Final successful run:
- https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51511714503
- Artifact ID: `17737786928`
- Artifact: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51511714503/artifacts/17737786928

The initially requested 2026-12-23 daily Metrics object returned HTTP 404. The workflow then selected 2026-12-22, downloaded the official ZIP and publisher checksum, and passed SHA256 verification.

Selected archive:
- `BTCUSDT-metrics-2026-12-22.zip`
- 288 rows
- all 288 rows parsed with valid `create_time` and positive finite `count_long_short_ratio`

## Archive-only diagnostics

For `count_long_short_ratio` in the 2026-12-22 object:

| Diagnostic | Result |
|---|---:|
| Rows | 288 |
| Valid ratio rows | 288 |
| Minimum | 1.9309088 |
| Median | 2.50849347 |
| Maximum | 3.16112656 |
| Non-positive values | 0 |
| Duplicate timestamps | 0 |
| Unique timestamps | 288 |
| Five-minute intervals | 287 / 287 |
| Other intervals | 0 |

If (and only if) the candidate field is a ratio of long-account share to short-account share and those shares sum to one, the algebraically implied long-account share is:

- Minimum implied share: 65.88%
- Maximum implied share: 75.97%

These are derived from the archive ratio, not separately observed account shares. They are not evidence that the mapping is correct.

## Official REST attempt

The workflow queried the official public endpoint for the same selected day:
`/futures/data/globalLongShortAccountRatio?symbol=BTCUSDT&period=5m&startTime=...&endTime=...&limit=500`

The GitHub Actions runner received HTTP 451 with Binance's restricted-location eligibility message. Therefore:
- API rows received by the runner: 0
- Archive-to-REST matched rows: 0
- No offset comparison is valid
- No archive-to-endpoint mapping is certified by this run

This is a retrieval/environment restriction, not evidence that the archive data is wrong.

Separately, the web retrieval path successfully returned five live public endpoint records for BTCUSDT at 5-minute granularity on 2026-12-24 04:05–04:25 UTC. For those five records, `longAccount + shortAccount = 1` exactly at the returned decimal precision; `longShortRatio` agrees with `longAccount / shortAccount` within a maximum absolute difference of approximately 0.00004981. This confirms the live response's internal arithmetic for five recent records only. It does not overlap the 2026-12-22 archive and cannot establish historical archive mapping.

## Interpretation

1. The 2026-12-22 archive object passes publisher checksum validation and has a clean 288-row five-minute timestamp grid for this field.
2. The candidate ratio values are positive and finite, with no missing or duplicate timestamps in this one-day object.
3. The current public REST endpoint's returned components are internally coherent on the five records inspected.
4. The historical REST-to-archive comparison remains unperformed because the runner was blocked by HTTP 451. The browser-accessible five-row live sample is not a substitute.
5. No conclusion can be made about earliest public availability, historical object-version stability, or a universal timestamp convention.

## Decision

Status for `count_long_short_ratio`:
- Archive integrity: **passed for one sampled daily object**
- Archive grid continuity: **passed for one sampled daily object**
- Candidate field arithmetic: **not independently testable from archive ratio-only field**
- Live public REST arithmetic: **passed on five recent records**
- Historical archive-to-REST mapping: **unverified**
- Earliest public availability: **unverified**

Keep this field excluded from strict point-in-time model features until a permitted official REST-to-archive row-level reconciliation is obtained. Do not infer trader psychology or trading edge from the one-day ratio distribution.

## Next research gate

1. Obtain historical public REST values for the same day through a compliant network path that is not subject to the runner's HTTP 451 restriction.
2. Compare exact timestamps and candidate offsets, with row-level values and rounded equality—not correlation alone.
3. Repeat on several days, including month boundaries and historical Metrics republication windows.
4. Keep top-trader endpoints separate: Binance documentation requires an API key for both top-trader account and top-trader position ratio endpoints. No credentials were used or requested in this round.
