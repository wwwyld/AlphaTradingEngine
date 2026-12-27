# Round 19 — Sensitivity to distance-bin design in conditional calibration

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: same frozen round-09 H2/control daily risk panel  
Reproduction: `python tools/research/calibration_sensitivity19.py`

## Question

Round 18 found that distance-conditional calibration improves forward-year LogLoss, but the chosen five distance bands and shrinkage constant may be arbitrary. This round varies the number of bands (2, 3, and 5) and shrinkage strength (k=10,20,40), without changing the underlying event panel or base-model procedure.

## Frozen evaluation procedure

- Calibration predictions are generated quarter-by-quarter inside the previous calendar year. Each quarter's model trains only on event starts before that quarter minus 30 days.
- The final base model trains on all pre-test events with a 30-day event-start purge.
- Band-specific logit residuals are estimated only from prior-year forward/OOF predictions.
- Each band residual is shrunk toward the global intercept shift by `n_events / (n_events + k)`.
- Test years are 2025 and 2026. Test outcomes are next-24h first boundary close-crossing labels.
- Paired bootstrap resamples whole test events (300 replicates). Negative metric deltas favor calibration over raw.

## Main results

| Year | Method | AUC | Brier | LogLoss | Predicted mean | Observed mean |
|---|---|---:|---:|---:|---:|---:|
| 2025 | Raw | 0.9192 | 0.02869 | 0.11726 | 5.11% | 3.27% |
| 2025 | Global intercept | 0.9192 | 0.02878 | 0.11377 | 3.92% | 3.27% |
| 2025 | 2 bands, k=20 | 0.9286 | 0.02593 | 0.09941 | 4.22% | 3.27% |
| 2025 | 3 bands, k=20 | 0.9302 | 0.02619 | 0.09621 | 4.43% | 3.27% |
| 2025 | 5 bands, k=20 | 0.9302 | 0.02624 | 0.09640 | 4.48% | 3.27% |
| 2026 | Raw | 0.9312 | 0.01913 | 0.08238 | 3.79% | 2.11% |
| 2026 | Global intercept | 0.9312 | 0.01901 | 0.07887 | 2.90% | 2.11% |
| 2026 | 2 bands, k=20 | 0.9317 | 0.01873 | 0.07469 | 2.47% | 2.11% |
| 2026 | 3 bands, k=20 | 0.9290 | 0.01865 | 0.07197 | 2.54% | 2.11% |
| 2026 | 5 bands, k=20 | 0.9290 | 0.01865 | 0.07183 | 2.55% | 2.11% |

Across both years, distance-conditional shrinkage improves LogLoss versus raw and global intercept. However, the best Brier/AUC combination differs by year and band design. More bins do not deliver a consistent advantage over the simpler 2- or 3-band schemes.

## Event-cluster bootstrap: paired change vs raw

| Year | Method | ΔBrier mean | 95% interval | ΔLogLoss mean | 95% interval |
|---|---|---:|---:|---:|---:|
| 2025 | 2 bands, k=20 | -0.00288 | [-0.00482,-0.00115] | -0.01823 | [-0.02558,-0.01210] |
| 2025 | 3 bands, k=20 | -0.00260 | [-0.00434,-0.00093] | -0.02122 | [-0.02678,-0.01518] |
| 2025 | 5 bands, k=20 | -0.00255 | [-0.00430,-0.00089] | -0.02108 | [-0.02639,-0.01537] |
| 2026 | 2 bands, k=20 | -0.00040 | [-0.00169,0.00074] | -0.00751 | [-0.01405,0.00027] |
| 2026 | 3 bands, k=20 | -0.00049 | [-0.00166,0.00049] | -0.01027 | [-0.01619,-0.00327] |
| 2026 | 5 bands, k=20 | -0.00049 | [-0.00166,0.00048] | -0.01044 | [-0.01612,-0.00384] |

The 2025 improvements are stronger. In 2026, LogLoss improves reliably for 3/5 bands, while Brier intervals cross zero for all tested configurations. The 2-band 2026 LogLoss interval also narrowly crosses zero. This is not evidence for one universally optimal binning scheme.

## Interpretation

1. **The gain is not dependent on exactly five bands.** Two- and three-band calibrators also improve forward-year LogLoss.
2. **More bands do not reliably improve the result.** Five bands are nearly tied with three bands, and their estimates rely on sparse far-distance cells.
3. **The optimal k is not stable by metric or year.** Stronger shrinkage tends to improve 2026 Brier slightly, while k=20 is generally competitive on LogLoss.
4. **AUC is not the calibration objective.** Band-specific offsets can reorder rows across bands; a small AUC change does not mean probability calibration failed.
5. Test event counts remain modest (62 and 46). The 2026 Brier intervals include zero, so claims must remain qualified.

## Conclusion

The evidence favors a **coarse distance-conditional correction with shrinkage**, not a finely segmented probability table. Three bands (near 0–2%, middle 2–5%, farther 5%+) are a reasonable research candidate because they capture the major empirical gradient without proliferating sparse cells. This is not yet a deployed probability model: it still needs another untouched time block or independent market validation.

No result here forecasts price direction or defines an entry/exit signal.
