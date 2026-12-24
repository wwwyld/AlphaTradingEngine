# Round 74 — signed crowd-composition direction diagnostic

Date: 2026-12-24
Reproduction workflow: [51616888082](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51616888082) — completed successfully.
Artifact: `g29-round73-pretransition-placebo-51616888082` (ID 17779678850); contains `round73-results.json` and `round74-signed-direction-results.json`.
Uses the exact 82 matched event/control pairs from Round 73.
Reproduction script: `tools/research/ratio_gap_signed_direction74.py`
Workflow: `g29-round73-pretransition-placebo.yml` runs Round 73 followed by Round 74.

## Question

The Round 73 pooled path statistic showed elevated *absolute movement* in the crowd-composition feature before some price-state transitions. Does the **sign** of that movement point toward the subsequent up/down transition?

This is a directional diagnostic, not a trade backtest.

## Feature and label

Using the same Round 72/73 composition feature:

`G = log(sum_toptrader_long_short_ratio) - 0.5 * (log(count_long_short_ratio) + log(count_toptrader_long_short_ratio))`

Signed lead change:

`delta_G = G(at 5m before onset) - G(at 30m before onset)`

A hit means delta_G > 0 for a subsequent up transition, or delta_G < 0 for a subsequent down transition. The same test is applied to each matched stable-state control window.

## Preliminary exact recomputation from the Round 73 raw artifact

| Sample | Direction hits | Accuracy | Wilson 95% CI |
|---|---:|---:|---:|
| Event lead windows | 44 / 82 | 53.7% | [42.9%, 64.0%] |
| Matched controls | 50 / 82 | 61.0% | [50.2%, 70.8%] |

Paired event/control contingency:
- Both correct: 26
- Event correct only: 18
- Control correct only: 24
- Both wrong: 14
- Exact two-sided McNemar p = 0.441

By transition:
- Range-to-up: event 23/47 (48.9%); matched control 29/47 (61.7%).
- Range-to-down: event 21/35 (60.0%); matched control 21/35 (60.0%).

By year:
- 2024: 18/26 (69.2%).
- 2025: 12/26 (46.2%).
- 2026: 14/30 (46.7%).

## Interpretation

1. The signed feature does **not** show directional edge in this sample. Its 53.7% hit rate is statistically compatible with 50%; exact binomial two-sided p is approximately 0.581.
2. Matched controls do at least as well (61.0%); the paired exact McNemar test does not show event windows outperforming controls (p = 0.441).
3. The up-transition subset is below 50%, and the 2025/2026 yearly results are also below 50%. The 2024 result does not persist.
4. This reconciles the Round 73 result: absolute pre-transition path movement can be elevated while its **direction is not informative**. More movement is not the same as a forecast.
5. This argues against using the current G scalar as a long/short direction signal. If further work is justified, test it only as a possible transition-instability / risk-context feature, with independent OOS validation and PIT availability proof.

## Reproduction confirmation

The GitHub Actions run reran the Round 73 archive download/checksum verification, completed the Round 73 lead/placebo script, executed this Round 74 diagnostic, and uploaded both JSON outputs. The reproduced Round 74 figures match the table above (44/82 event hits; 50/82 control hits; paired exact McNemar p=0.440799).

## Limitations and gate

- This is a secondary diagnostic on the same selected 82 pairs, not an independent holdout.
- 72 selected dates are not a continuous three-year sample; only 47 dates contributed matched events.
- The event definition, matching procedure, and scalar feature are unchanged from Round 73; selection bias remains possible.
- Archive field mapping and earliest historical public availability remain uncertified. No strategy integration is permitted.
- The CI workflow reruns Round 73 and Round 74 from the downloaded daily archives and stores the full JSON output. Until that reproducibility run passes, these figures remain a local recomputation from the Round 73 artifact.
