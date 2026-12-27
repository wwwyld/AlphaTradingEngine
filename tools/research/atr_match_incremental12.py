#!/usr/bin/env python3
"""ATR-distance incremental-value and matched-overlap test (research round 12).

Inputs:
  G40_price_bars_1m.csv: timestamp_ms, trade_high, trade_low, trade_close
  control_sample09_panel.csv: cohort,event_id,timestamp,direction,day,dist,atrp,dist_atr,y

Market regime is lagged by one completed UTC daily bar to avoid using the
same day's final close to classify an intraday observation.
"""
import argparse
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

parser = argparse.ArgumentParser()
parser.add_argument("--price-bars", required=True)
parser.add_argument("--event-panel", required=True)
parser.add_argument("--output-prefix", default="atr_match_incremental12")
args = parser.parse_args()

raw = pd.read_csv(args.price_bars, usecols=["timestamp_ms", "trade_high", "trade_low", "trade_close"])
raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
raw = raw.set_index("ts")
daily = raw.resample("1D", label="left", closed="left").agg(
    {"trade_high": "max", "trade_low": "min", "trade_close": "last"}).dropna()
ema = daily.trade_close.ewm(span=200, adjust=False, min_periods=200).mean()
slope = ema / ema.shift(30) - 1
regime = pd.Series(np.select([
    (daily.trade_close > ema) & (slope > 0),
    (daily.trade_close < ema) & (slope < 0)
], ["bull", "bear"], default="transition"), index=daily.index).shift(1)

r = pd.read_csv(args.event_panel, parse_dates=["timestamp"])
r["event_start"] = pd.to_datetime(r.timestamp, utc=True)
r["obs_time"] = r.event_start + pd.to_timedelta(r.day, unit="D")
r["regime"] = regime.reindex(r.obs_time.dt.floor("D")).to_numpy()
r = r.replace([np.inf, -np.inf], np.nan).dropna(
    subset=["dist", "dist_atr", "atrp", "day", "y", "regime"]).copy()
r["grp"] = np.select([r.dist_atr <= 2, r.dist_atr >= 4],
                     ["near_atr", "far_atr"], default="middle")
print("PANEL", "rows", len(r), "events", r.event_id.nunique(),
      "positive_rows", int(r.y.sum()))

# One-to-one nearest-neighbour matching, stratified by cohort, direction and
# lagged regime. No same-event matching and no row reuse.
summaries = []
for age_tol in [1, 3, 7, 14]:
    for caliper in [0.0025, 0.005, 0.01, 0.02]:
        pairs = []
        for _, g in r[r.grp.isin(["near_atr", "far_atr"])].groupby(
                ["cohort", "direction", "regime"]):
            near, far = g[g.grp == "near_atr"], g[g.grp == "far_atr"]
            candidates = []
            for ni, nr in near.iterrows():
                for fi, fr in far.iterrows():
                    if nr.event_id == fr.event_id:
                        continue
                    age_gap = abs(int(nr.day) - int(fr.day))
                    dist_gap = abs(float(nr.dist) - float(fr.dist))
                    if age_gap <= age_tol and dist_gap <= caliper:
                        candidates.append((dist_gap, age_gap, ni, fi))
            candidates.sort()
            used_near, used_far = set(), set()
            for dist_gap, age_gap, ni, fi in candidates:
                if ni in used_near or fi in used_far:
                    continue
                nr, fr = r.loc[ni], r.loc[fi]
                used_near.add(ni)
                used_far.add(fi)
                pairs.append({
                    "cohort": nr.cohort, "direction": nr.direction, "regime": nr.regime,
                    "near_event": nr.event_id, "far_event": fr.event_id,
                    "near_y": int(nr.y), "far_y": int(fr.y),
                    "near_dist": nr.dist, "far_dist": fr.dist,
                    "near_dist_atr": nr.dist_atr, "far_dist_atr": fr.dist_atr,
                    "distance_gap": dist_gap, "age_gap_days": age_gap,
                    "age_tolerance": age_tol, "distance_caliper": caliper})
        q = pd.DataFrame(pairs)
        if len(q):
            summaries.append({
                "age_tolerance_days": age_tol, "distance_caliper": caliper,
                "pairs": len(q), "near_events": q.near_event.nunique(),
                "far_events": q.far_event.nunique(),
                "near_positive_rows": int(q.near_y.sum()),
                "far_positive_rows": int(q.far_y.sum()),
                "near_rate": q.near_y.mean(), "far_rate": q.far_y.mean(),
                "median_distance_gap": q.distance_gap.median(),
                "median_near_atr": q.near_dist_atr.median(),
                "median_far_atr": q.far_dist_atr.median()})
            if age_tol == 3 and caliper == 0.02:
                q.to_csv(args.output_prefix + "_matched_pairs.csv", index=False)
pd.DataFrame(summaries).to_csv(args.output_prefix + "_matching_sensitivity.csv", index=False)

# Three chronological 90-day test blocks with 30-day event-start purge.
folds = [("2025-07-01", "2025-09-29"),
         ("2026-01-01", "2026-03-31"),
         ("2026-07-01", "2026-09-29")]
categorical = ["direction", "cohort", "regime"]
models = {
    "base_raw_distance_controls": ["dist", "day"],
    "plus_atr_distance": ["dist", "day", "dist_atr"]}
metrics, predictions = [], []
for start, end in folds:
    s, e = pd.Timestamp(start, tz="UTC"), pd.Timestamp(end, tz="UTC")
    train = r[r.event_start < s - pd.Timedelta(days=30)].copy()
    test = r[(r.event_start >= s) & (r.event_start < e)].copy()
    test = test[test.event_start + pd.Timedelta(days=30) <=
                r.obs_time.max() + pd.Timedelta(days=1)].copy()
    if train.y.nunique() < 2 or test.y.nunique() < 2:
        continue
    fold_pred = test[["cohort", "event_id", "timestamp", "day", "direction",
                      "regime", "dist", "dist_atr", "y"]].copy()
    fold_pred["fold"] = start
    print("\nFOLD", start, end, "train_events", train.event_id.nunique(),
          "test_events", test.event_id.nunique(), "test_rows", len(test))
    for name, numeric in models.items():
        prep = ColumnTransformer([
            ("num", StandardScaler(), numeric),
            ("cat", OneHotEncoder(handle_unknown="ignore"), categorical)])
        model = make_pipeline(prep, LogisticRegression(C=0.1, max_iter=3000))
        model.fit(train[numeric + categorical], train.y)
        pred = model.predict_proba(test[numeric + categorical])[:, 1]
        row = {"fold": start, "model": name, "test_events": test.event_id.nunique(),
               "test_rows": len(test), "auc": roc_auc_score(test.y, pred),
               "brier": brier_score_loss(test.y, pred),
               "logloss": log_loss(test.y, pred, labels=[0, 1]),
               "pred_mean": pred.mean(), "observed_rate": test.y.mean()}
        metrics.append(row)
        fold_pred[name + "_pred"] = pred
        print(row)
    predictions.append(fold_pred)

m = pd.DataFrame(metrics)
m.to_csv(args.output_prefix + "_fold_metrics.csv", index=False)
if len(m):
    print("\nMACRO AVERAGE")
    print(m.groupby("model")[["auc", "brier", "logloss"]].mean().to_string())
    print("\nROW-WEIGHTED AVERAGE")
    print(m.groupby("model").apply(lambda x: pd.Series({
        "auc_weighted": np.average(x.auc, weights=x.test_rows),
        "brier_weighted": np.average(x.brier, weights=x.test_rows),
        "logloss_weighted": np.average(x.logloss, weights=x.test_rows)
    }), include_groups=False).to_string())
    pd.concat(predictions, ignore_index=True).to_csv(
        args.output_prefix + "_oot_predictions.csv", index=False)
print("\nUse foldwise AUC and macro average as primary results; do not pool "
      "predictions from separately fitted folds into one headline AUC.")
