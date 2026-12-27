# Round 20 — Does distance calibration transfer between H2 and ordinary controls?

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: frozen round-09 H2/control daily risk panel  
Reproduction: `python tools/research/cohort_transfer20.py`

## Question

Rounds 18–19 found that a coarse distance-conditional calibration layer improves forward-year LogLoss. But the correction may be specific to H2 events or to ordinary randomly sampled timepoints. This round tests pooled calibration, H2-only calibration, and control-only calibration, then applies each to pooled, H2-only, and control-only forward test sets.

## Method

- Freeze the round-09 event queues, parent boundaries, daily at-risk rows, and next-24h first 4h-close-crossing label.
- Use the same prior-completed-day EMA200/slope regime.
- Generate prior-year quarterly forward/OOF predictions with a 30-day event-start purge; fit the final base model on pre-test history with the same purge.
- Use a three-band distance calibration (0–2%, 2–5%, 5%+) with k=20 shrinkage toward a global intercept correction.
- Calibrator source: pooled, H2 only, or control only. Test target: pooled, H2 only, or control only.
- Whole-event paired bootstrap (100 resamples in this diagnostic run) compares the distance-conditional calibrator against raw model predictions. Intervals are approximate because bootstrap repetitions are limited.

## Forward-year results

### 2025

| Calibration source → test cohort | Events | Raw Brier | Calibrated Brier | Raw LogLoss | Calibrated LogLoss |
|---|---:|---:|---:|---:|---:|
| Pooled → pooled | 62 | 0.02869 | 0.02619 | 0.11726 | 0.09621 |
| Pooled → H2 | 31 | 0.03165 | 0.02985 | 0.12659 | 0.10994 |
| Pooled → control | 31 | 0.02598 | 0.02284 | 0.10870 | 0.08361 |
| H2 only → control | 31 | 0.02598 | 0.02267 | 0.10870 | 0.08407 |
| Control only → H2 | 31 | 0.03165 | 0.03112 | 0.12659 | 0.11498 |

Both single-cohort calibrators transfer directionally in 2025, but their performance is asymmetric. H2-only calibration transfers to control well; control-only calibration to H2 improves LogLoss but has a weaker Brier improvement.

### 2026

| Calibration source → test cohort | Events | Raw Brier | Calibrated Brier | Raw LogLoss | Calibrated LogLoss |
|---|---:|---:|---:|---:|---:|
| Pooled → pooled | 46 | 0.01913 | 0.01865 | 0.08238 | 0.07198 |
| Pooled → H2 | 23 | 0.02513 | 0.02449 | 0.09653 | 0.09031 |
| Pooled → control | 23 | 0.01452 | 0.01415 | 0.07148 | 0.05785 |
| H2 only → control | 23 | 0.01452 | 0.01391 | 0.07148 | 0.05987 |
| Control only → H2 | 23 | 0.02513 | 0.02468 | 0.09653 | 0.09862 |

The asymmetry is clearer in 2026: H2-only calibration still improves the control cohort, but control-only calibration slightly worsens H2 LogLoss. The cohorts should not be assumed interchangeable for probability calibration.

## Paired whole-event bootstrap

Selected ΔLogLoss intervals (negative favors calibration):

| Year | Calibration source → test cohort | ΔLogLoss mean | 95% interval |
|---|---|---:|---:|
| 2025 | Pooled → pooled | -0.02142 | [-0.02657,-0.01644] |
| 2025 | H2 only → control | -0.02482 | [-0.03294,-0.01689] |
| 2025 | Control only → H2 | -0.01144 | [-0.01665,-0.00407] |
| 2026 | Pooled → pooled | -0.01059 | [-0.01595,-0.00299] |
| 2026 | H2 only → control | -0.01164 | [-0.01559,-0.00705] |
| 2026 | Control only → H2 | +0.00197 | [-0.01732,+0.03369] |

The control-only to H2 transfer in 2026 is not reliable; its interval is wide and includes meaningful improvement and deterioration. H2-only to control transfer is more consistent in these two test years, but this is still a small single-market sample.

## Interpretation

1. The distance-gradient correction is not exclusively an H2 artifact: calibration learned from H2 improves control in both years.
2. Transfer is asymmetric. A control-only correction does not reliably transfer back to H2, especially in 2026.
3. Pooled calibration is the safer default among tested choices because it uses both cohorts and avoids assuming one cohort represents the other.
4. The H2 and control test sets are small (31 events per cohort in 2025; 23 each in 2026). The 2026 control-only → H2 bootstrap interval is particularly wide.
5. A calibration layer can improve LogLoss without improving AUC. It adjusts probability levels; it does not create directional predictive information.

## Conclusion

The evidence supports a shared coarse distance-risk structure, but **not a fully shared cohort-specific probability calibration law**. Keep pooled calibration as the research baseline; do not use an H2-only or control-only calibration table as a universal rule. A larger independent market/time sample is required before claiming transferability.

This is structural-risk research only, not a price-direction forecast or trading signal.
