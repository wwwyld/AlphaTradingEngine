# Round 57 — Current Metrics OI valuation time versus official mark-price klines

Date: 2026-12-24  
Workflow: [GitHub Actions run 51474036717](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51474036717)  
Artifact: [round57-oi-markprice-alignment-51474036717](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51474036717/artifacts/17722750919)

## Objective

Round 52 could not access the Futures REST API (HTTP 451). This test uses a separate official public archive to investigate the current Metrics open-interest valuation timestamp without calling the REST endpoint.

For each Metrics row:
`implied_price = sum_open_interest_value / sum_open_interest`

Compare this implied price against:
- the close of the preceding 5m mark-price candle, whose close is at row label T;
- the close of the 5m candle opening at T, whose close is at T+5m.

## Data and integrity

Dates:
- 2026-06-24
- 2026-06-25
- 2026-11-15
- 2026-11-16
- 2026-09-28

For each date, the Metrics ZIP and markPriceKlines 5m ZIP were downloaded from Binance Vision and their publisher SHA256 checksums passed. Each file had 288 rows/bars; 287 rows were comparable because the preceding candle for the first row was outside the same-day file.

## Results

| Date | N | Median abs log error: previous candle close at T | Mean abs log error | Within 1 bp | Median abs log error: same-label candle close at T+5m |
|---|---:|---:|---:|---:|---:|
| 2026-06-24 | 287 | 0.000000 | 0.000000835 | 286 | 0.000788 |
| 2026-06-25 | 287 | 0.000000 | 0.000003398 | 285 | 0.000757 |
| 2026-11-15 | 287 | 0.000000 | ~0 | 287 | 0.001147 |
| 2026-11-16 | 287 | 0.000000 | ~0 | 287 | 0.001060 |
| 2026-09-28 | 287 | 0.000000 | 0.000000006 | 287 | 0.000679 |

For all five current objects, the implied price is essentially identical to the mark-price close at T. On November 15, November 16 and September 28, all 287 comparable rows were within 1 bp of that price. The alternative T+5m alignment is materially worse.

## Interpretation

This is strong independent evidence that, for the current downloaded Metrics object versions, `sum_open_interest` and `sum_open_interest_value` describe an OI valuation at the period end T, not T+5m.

It is not a direct REST API comparison and does not certify all symbols or historical archive versions. It also does not establish the earliest time the OI observation became publicly available. The ratio is an implied valuation price; the test assumes the value is marked using the official mark-price series.

The result is consistent with the current USD-M REST documentation, which describes `openInterestHist.timestamp` as the period end. It contrasts with Issue #491's earlier report that the mid-2026 start-labeled archive rows reflected OI at T+5m. Round 54 shows those sampled June objects were last modified on December 11–12, which is consistent with a later archive regeneration.

## Engineering decision

- For current-version OI fields, treat `create_time=T` as the snapshot/valuation instant T only after the file's version and field-level validation pass.
- Do not apply this OI timing result to taker-flow or trader-ratio fields.
- Preserve the raw file version, SHA256, Last-Modified, ETag and retrieval time.
- Keep earliest public availability separate from the observation timestamp.

**Conclusion level:** strong mark-price cross-check for the current BTCUSDT archive objects; not a historical version-wide certification.
