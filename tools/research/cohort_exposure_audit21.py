#!/usr/bin/env python3
"""Round 21 audit: quantify exposure weighting and event-duration imbalance.

This is a diagnostic companion to cohort_transfer20.py. It does not refit a
predictive model. It checks whether row-level calibration summaries are
dominated by long-lived event clusters and contrasts row-weighted with
equal-event summaries, overall and within distance bands.

Usage:
  python tools/research/cohort_exposure_audit21.py \
    --event-panel control_sample09_panel.csv \
    --output-prefix cohort_exposure21
"""
import argparse
import numpy as np
import pandas as pd

p = argparse.ArgumentParser()
p.add_argument("--event-panel", required=True)
p.add_argument("--output-prefix", default="cohort_exposure21")
a = p.parse_args()

r = pd.read_csv(a.event_panel, parse_dates=["timestamp"])
required = {"timestamp", "cohort", "event_id", "day", "dist", "y"}
missing = required - set(r.columns)
if missing:
    raise ValueError(f"missing columns: {sorted(missing)}")
r["event_start"] = pd.to_datetime(r.timestamp, utc=True)
r["event_key"] = r.cohort.astype(str) + "|" + r.event_id.astype(str)
r["band"] = pd.cut(r.dist, [0, .02, .05, .10, .20, 1],
                   labels=["0-2", "2-5", "5-10", "10-20", "20+"],
                   right=False, include_lowest=True)

# Each event's total exposure, duration, and within-event outcome rate.
events = (r.groupby(["cohort", "event_key"], observed=True)
          .agg(event_start=("event_start", "min"),
               rows=("y", "size"), max_day=("day", "max"),
               positive_rows=("y", "sum"), ever_positive=("y", "max"),
               mean_dist=("dist", "mean"))
          .reset_index())
events["row_share"] = events["rows"] / events.groupby("cohort")["rows"].transform("sum")
events.to_csv(a.output_prefix + "_events.csv", index=False)

summary = []
for cohort, g in r.groupby("cohort", observed=True):
    ev = events[events.cohort == cohort]
    summary.append({
        "cohort": cohort, "events": ev.event_key.nunique(), "rows": len(g),
        "rows_per_event_mean": ev.rows.mean(),
        "rows_per_event_median": ev.rows.median(),
        "rows_per_event_p90": ev.rows.quantile(.9),
        "event_row_count_cv": ev.rows.std(ddof=1) / ev.rows.mean(),
        "row_weighted_y_rate": g.y.mean(),
        "equal_event_mean_of_event_y_rate": ev.positive_rows.div(ev.rows).mean(),
        "events_with_any_positive": int(ev.ever_positive.sum()),
        "event_positive_share": ev.ever_positive.mean(),
    })
pd.DataFrame(summary).to_csv(a.output_prefix + "_cohort_summary.csv", index=False)

bands = []
for (cohort, band), g in r.groupby(["cohort", "band"], observed=True):
    per_event = (g.groupby("event_key", observed=True)
                 .agg(rows=("y", "size"), y_rate=("y", "mean"),
                      any_positive=("y", "max")))
    bands.append({
        "cohort": cohort, "distance_band": str(band),
        "rows": len(g), "events": len(per_event),
        "positive_rows": int(g.y.sum()),
        "row_weighted_y_rate": g.y.mean(),
        "equal_event_mean_y_rate": per_event.y_rate.mean(),
        "events_with_any_positive": int(per_event.any_positive.sum()),
        "event_positive_share": per_event.any_positive.mean(),
        "median_rows_per_event_in_band": per_event.rows.median(),
    })
pd.DataFrame(bands).to_csv(a.output_prefix + "_distance_bands.csv", index=False)

# Check temporal proximity across H2/control starts. This does not prove
# dependence, but reveals whether the two cohorts sample nearby market episodes.
starts = (r[["cohort", "event_key", "event_start"]].drop_duplicates()
          .sort_values("event_start").reset_index(drop=True))
h2 = starts[starts.cohort.astype(str).str.lower().eq("h2")].copy()
ct = starts[starts.cohort.astype(str).str.lower().eq("control")].copy()
if len(h2) and len(ct):
    nearest = []
    ct_ns = ct.event_start.astype("int64").to_numpy()
    for row in h2.itertuples():
        j = int(np.argmin(np.abs(ct_ns - row.event_start.value)))
        delta = abs(ct_ns[j] - row.event_start.value) / 86400e9
        nearest.append({"h2_event": row.event_key,
                        "nearest_control_event": ct.iloc[j].event_key,
                        "nearest_start_gap_days": delta})
    pd.DataFrame(nearest).to_csv(a.output_prefix + "_cross_cohort_nearest.csv", index=False)

print("COHORT SUMMARY")
print(pd.DataFrame(summary).to_string(index=False))
print("\nDISTANCE BANDS")
print(pd.DataFrame(bands).to_string(index=False))
print("\nInterpretation: row-weighted rates estimate per-exposure-day hazard; "
      "equal-event summaries estimate average event behaviour. They are "
      "different estimands and must not be substituted for one another.")
