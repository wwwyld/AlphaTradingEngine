# Round 75 — time-split crowd-instability risk-context diagnostic

Date: 2026-12-24
Script: `tools/research/ratio_gap_risk_context75.py`
Workflow: [51617544080](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51617544080) — completed successfully.
Artifact: `g29-round73-pretransition-placebo-51617544080` (ID 17781391276), containing the Round 73/74/75 JSON results.

## Question

Can the absolute path variation of the crowd-composition feature distinguish pre-transition windows from matched stable-state controls, without trying to predict long/short direction?

This is a risk-context discrimination experiment, not a live alert test or trading backtest.

## Design

- Reuses the 82 matched event/control pairs from Round 73.
- Training: 2024 only (26 pairs across 15 contributing dates).
- Test: 2025 and 2026 (56 pairs across 32 contributing dates).
- Select one threshold on 2024 by maximizing Youden J, then freeze it for 2025-2026.
- Compare two pre-onset features:
  - `path`: sum of absolute step-to-step changes in G over the 30m-to-5m lead window.
  - `net`: absolute difference between G at the two endpoints of the same window.
- Confidence intervals use date-cluster bootstrap (2,000 resamples), preserving within-date matched pairs.

## Preliminary recomputation

| Feature | Frozen 2024 threshold | 2025-2026 AUC | AUC date-bootstrap 95% CI | Balanced accuracy | Balanced accuracy 95% CI |
|---|---:|---:|---:|---:|---:|
| Absolute path | 0.012417 | 0.670 | [0.562, 0.776] | 64.3% | [55.7%, 72.7%] |
| Absolute net change | 0.006415 | 0.580 | [0.467, 0.691] | 51.8% | [42.1%, 61.6%] |

Absolute path results by year, using the same frozen 2024 threshold:

| Test year | Pairs | AUC | Balanced accuracy |
|---|---:|---:|---:|
| 2025 | 26 | 0.599 | 55.8% |
| 2026 | 30 | 0.701 | 71.7% |

Year-specific path results with date-bootstrap 95% intervals: 2025 AUC 0.599 [0.434, 0.743], balanced accuracy 55.8% [41.7%, 68.5%]; 2026 AUC 0.701 [0.555, 0.846], balanced accuracy 71.7% [62.0%, 81.5%]. Each year contains only 26 or 30 matched pairs, so estimates remain noisy.

## Interpretation

1. Absolute path variation separates the selected transition windows from matched controls better than endpoint net movement in this time split.
2. The effect is not stable enough to call a robust detector: 2025 is weak, 2026 is better, and uncertainty is substantial.
3. The feature is non-directional. It may eventually inform a temporary risk reduction or "unstable transition" state, but cannot select long versus short.
4. The threshold was fitted on a small 2024 sample (26 pairs / 15 dates), so even the frozen-threshold test is exploratory.
5. This is a secondary time-split analysis of the same selected 82 pairs from Round 73/74, not an independent event census. The event and control windows were selected/matched under the Round 73 procedure.
6. Archive-to-REST field mapping and earliest public availability remain uncertified. This feature is not point-in-time approved and must not enter strategy execution.

## Decision

Keep G29 disabled. The only candidate worth carrying forward is absolute path variation as a possible non-directional risk-context feature. Before any C-group strategy integration, require a broader continuous sample, year-rolling validation, a fresh event definition, PIT availability evidence, and an ablation against G28 alone.

## Reproduction confirmation

GitHub Actions run 51617544080 completed successfully: Round 73 archive download/checksum validation passed, Round 73 and Round 74 completed, Round 75 completed, and the artifact was uploaded. The JSON output reproduces the values above. The workflow success validates script execution and archive checksums; it does not certify the Metrics field mapping or earliest historical availability.
