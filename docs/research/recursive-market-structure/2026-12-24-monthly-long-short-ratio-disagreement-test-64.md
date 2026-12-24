# Round 64 — 36-month monthly-sampled long/short ratio disagreement

Date: 2026-12-24  
Status: 36 checksum-verified monthly samples analyzed; exploratory only

## Objective

Expand Round 63 from three selected days to one fixed calendar-day sample per month across 2024–2026. The purpose is to test whether the observed distinction between account-count ratios and top-trader position ratio appears across multiple calendar years.

## Reproducibility

- Script: [`long_short_monthly_audit64.py`](../../../tools/research/long_short_monthly_audit64.py)
- Workflow: [`ci.yml`](../../../.github/workflows/ci.yml), job `round64-monthly-long-short-audit`
- Run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51513622619
- Artifact ID: `17739060380`
- Artifact: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51513622619/artifacts/17739060380
- Sample dates: the 15th of each month, January 2024 through December 2026 (36 dates).
- All 36 Metrics ZIPs and all 36 BTCUSDT 5m Kline ZIPs passed publisher SHA256 verification.
- 10,363 valid joint rows were analyzed. One date, 2025-04-15, had only 283 valid joint rows: five Metrics rows had zero open interest and null values for all three long/short ratio fields. Those five rows were excluded, not imputed.

This is one fixed day per month, not a random daily sample or a complete three-year panel. It can test recurrence across months but cannot estimate full-period time prevalence.

## Finding 1 — absolute directional disagreement is present

Direction convention: ratio > 1 is L (long side larger), ratio < 1 is S (short side larger). It is not a percentage share.

Across 10,363 valid observations:

| Pattern: global account / top-trader account / top-trader position | Rows | Share |
|---|---:|---:|
| L / L / L | 7,113 | 68.64% |
| S / S / L | 1,894 | 18.28% |
| S / L / L | 488 | 4.71% |
| S / S / S | 457 | 4.41% |
| L / L / S | 405 | 3.91% |
| L / S / L | 4 | 0.04% |
| S / L / S | 2 | 0.02% |

The three indicators were not on the same side of 1 in 2,793 observations (26.95%). The most common disagreement was `S|S|L`: both account-count ratios below 1 while the top-trader position ratio remained above 1.

This is not a small isolated pattern:
- `S|S|L` appeared in 10 of 12 sampled 2024/2025 dates combined, and was the dominant pattern on seven dates.
- `L|L|S` appeared as the entire day's pattern on 2024-09-15.
- `S|S|S` appeared for all observations on 2026-04-15 and for 58.7% of valid observations on 2026-05-15.
- `L|L|L` was the dominant pattern on 26 of 36 sampled days.

## Finding 2 — year-level pattern mix changes

| Year | Valid rows | L/L/L | S/S/L | S/L/L | S/S/S | L/L/S |
|---|---:|---:|---:|---:|---:|---:|
| 2024 | 3,456 | 61.5% | 28.4% | 1.6% | 0.0% | 8.3% |
| 2025 | 3,451 | 63.5% | 26.4% | 10.1% | 0.0% | 0.0% |
| 2026 | 3,456 | 80.9% | 0.0% | 2.5% | 13.2% | 3.4% |

Interpretation:
- In the 2024 and 2025 monthly samples, `S|S|L` was common: account-count measures were on the short-dominant side while the top-trader position ratio was long-dominant.
- In the 2026 samples, `L|L|L` was more frequent, while a new sampled pattern `S|S|S` appeared in April and May.
- This is calendar-year heterogeneity in a small fixed-date sample, not proof of a structural market regime shift.

## Finding 3 — account-count ratios co-move; position ratio does not have a stable change relationship

Across the 36 daily samples, the median of daily 5-minute first-difference log-ratio correlations was:

| Pair | Median daily correlation | Range across days | Median daily opposite-change rate |
|---|---:|---:|---:|
| Global account vs top-trader account | 0.945 | 0.451 to 0.997 | 11.5% |
| Global account vs top-trader position | 0.176 | -0.840 to 0.960 | 49.8% |
| Top-trader account vs top-trader position | 0.337 | -0.899 to 0.960 | 43.9% |

The account-count measures have consistently aligned short-term changes in this sample. The position ratio's changes are much less consistently related to either account-count measure; in a typical sampled day, its direction opposed the global account ratio about half the time.

The wide daily ranges matter: there are days when the position ratio moves with account ratios and days when it moves against them. It is not a fixed inverse relationship.

## Finding 4 — market-state relation is not yet stable

The script also compared candidate ratios with a trailing-1h BTC price-state classification (up > +0.5%, down < -0.5%, otherwise range), using -5m, 0m, and +5m timestamp offsets. The resulting state-level means vary by year and by field; no single ordering transfers consistently across all three years.

This is not a point-in-time validation. The Metrics timestamp contract remains unverified, and the coarse state classifier and fixed date sample do not support causal or predictive claims.

## Data-quality and inference limits

1. The three Metrics-to-REST field mappings remain candidate mappings. Historical row-level REST reconciliation is still incomplete.
2. Top-trader account and position endpoints require API-key access. No credentials were requested or used.
3. All archive objects were verified against publisher SHA256, but checksum validity does not establish field semantics or earliest public availability.
4. The five missing rows on 2025-04-15 are an explicit source-data gap: zero OI and null values in all three candidate ratios.
5. Five-minute rows within a day are serially dependent. Daily samples—not 10,363 rows—are the meaningful replication units, and even the 36 dates are not randomly sampled.
6. The sample uses the 15th of each month. It does not estimate all-day or all-month prevalence and may miss short-lived transitions.
7. No psychological state is directly observed. A difference between account ratios and position ratio cannot identify who opened, closed, increased, or reduced positions.
8. No causal mechanism, predictive edge, or trading signal is established.

## Decision

Round 64 strengthens the hypothesis that **account-count breadth and position-weighted exposure are distinct dimensions**. The clearest recurring sample pattern is `S|S|L`, but its frequency varies by year and disappears in the 2026 sample in favor of `L|L|L` and `S|S|S`.

Next, do not jump to strategy testing. First:
1. Replace fixed 15th-of-month sampling with a reproducible randomized date sample or a wider daily panel.
2. Add month/day archive version metadata and preserve raw bytes.
3. Separate level disagreement from transition disagreement.
4. Test whether disagreement precedes or follows volatility/price-state transitions using strict timestamp availability rules.
5. Keep unverified fields out of point-in-time prediction models.
