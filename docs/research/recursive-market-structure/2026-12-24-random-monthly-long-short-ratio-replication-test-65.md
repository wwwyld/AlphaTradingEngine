# Round 65 — Seeded random-day monthly replication of long/short disagreement

Date: 2026-12-24  
Status: 36 checksum-verified random-date samples executed; exploratory replication

## Objective

Round 64 used the 15th day of each month. Round 65 tests whether its main result was an artifact of that fixed calendar date by selecting one different day within each month using a deterministic pseudorandom sequence.

- Period: January 2024–December 2026.
- One date per month, 36 dates total.
- Seed: `20261224`.
- Day-of-month constrained to 1–28 so every month has a valid date.
- Script: [`long_short_random_monthly_audit65.py`](../../../tools/research/long_short_random_monthly_audit65.py)
- Workflow: [`ci.yml`](../../../.github/workflows/ci.yml), job `round65-random-monthly-long-short-audit`
- Run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51514144996
- Artifact ID: `17739345467`
- Artifact: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51514144996/artifacts/17739345467
- All 36 Metrics and 36 5m Kline ZIPs passed publisher SHA256 verification.
- 10,368 valid joint observations; all 36 days supplied 288 valid rows.

## Finding 1 — Round 64's central pattern survives random-date sampling

Direction convention: L means ratio > 1; S means ratio < 1. Field order is global account / top-trader account / top-trader position.

| Pattern | Round 64 fixed 15th | Round 65 random day |
|---|---:|---:|
| L / L / L | 68.64% | 66.27% |
| S / S / L | 18.28% | 17.51% |
| S / L / L | 4.71% | 7.88% |
| S / S / S | 4.41% | 5.56% |
| L / L / S | 3.91% | 2.78% |
| Other rare patterns | 0.06% | 0.01% |

Rows where the three ratios were not all on the same side of 1:
- Round 64: 26.95%.
- Round 65: 28.17%.

The key `S|S|L` pattern is almost unchanged (18.28% vs 17.51%). This reduces the likelihood that the Round-64 result was caused only by sampling the 15th of each month.

## Finding 2 — account-count measures remain tightly coupled

Across daily samples, the median daily correlation of 5-minute first differences of log ratios was:

| Pair | Round 64 fixed 15th | Round 65 random day |
|---|---:|---:|
| Global account vs top-trader account | 0.945 | 0.951 |
| Global account vs top-trader position | 0.176 | 0.415 |
| Top-trader account vs top-trader position | 0.337 | 0.462 |

Median daily opposite-change rates in Round 65:
- Global account vs top-trader account: 12.5%.
- Global account vs top-trader position: 43.2%.
- Top-trader account vs top-trader position: 42.2%.

The position ratio is not always moving opposite to account ratios; its daily correlation ranges include both negative and positive values. The robust finding is weaker and more precise: account-count ratios co-move strongly, while position-ratio changes are materially less synchronized and more variable.

## Finding 3 — year-specific pattern composition is not stationary

Round 65 row-level pattern mix by year:

| Year | L/L/L | S/S/L | S/L/L | S/S/S | L/L/S |
|---|---:|---:|---:|---:|---:|
| 2024 | 62.3% | 8.9% | 20.5% | 0.0% | 8.3% |
| 2025 | 53.2% | 43.6% | 3.2% | 0.0% | 0.0% |
| 2026 | 83.3% | 0.0% | 0.0% | 16.7% | 0.0% |

The 2024 `S|L|L` share differs sharply from Round 64's fixed-date sample. That is a warning against overinterpreting any one calendar-day sample or assuming the same disagreement mix applies across all dates. The 2025 `S|S|L` pattern and 2026 `L|L|L` / `S|S|S` dominance are consistent with the broader calendar heterogeneity seen in Round 64.

## Decision

The cross-sectional conclusion is now replicated under a different deterministic within-month sampling scheme:

**Global account and top-trader account ratios usually move together. The top-trader position ratio is a distinct dimension and can disagree in absolute side as well as short-term change direction.**

What is *not* established:
- The candidate Metrics fields have not yet been certified by historical REST row-level reconciliation.
- The observation-time and earliest-availability contracts are not certified.
- The sampled dates are not a random sample of every day in the full period; one date per month still limits prevalence claims.
- No causal interpretation, psychological measurement, or trading edge is established.

## Next research gate

Before any predictive test, investigate whether the three candidate columns have stable field semantics and timestamp/version behavior across the archive. After that, a broader daily panel can test whether disagreement episodes are associated with OI changes, taker flow, and volatility changes, with strict availability-time controls.
