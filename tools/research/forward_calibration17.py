#!/usr/bin/env python3
"""Round 17: forward-year calibration transfer for the daily boundary-crossing hazard.

The outcome is whether a still-at-risk daily observation sees the first 4h-close
crossing of its fixed parent boundary in the next 24h. Calibration is performed
on forward/OOF predictions from the previous calendar year. Whole-event
bootstrap resampling is used for metric deltas.

Example:
  python forward_calibration17.py --price-bars G40_price_bars_1m.csv \
      --event-panel control_sample09_panel.csv --output-prefix forward_calibration17
"""
import argparse
import numpy as np
import pandas as pd
from scipy.special import expit, logit
from sklearn.compose import ColumnTransformer
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss
from sklearn.pipeline import make_pipeline
from sklearn.preprocessing import OneHotEncoder, StandardScaler

ap = argparse.ArgumentParser()
ap.add_argument("--price-bars", required=True)
ap.add_argument("--event-panel", required=True)
ap.add_argument("--output-prefix", default="forward_calibration17")
args = ap.parse_args()

raw = pd.read_csv(args.price_bars,
    usecols=["timestamp_ms", "trade_high", "trade_low", "trade_close"])
raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
raw = raw.set_index("ts")
daily = raw.resample("1D", label="left", closed="left").agg({
    "trade_high": "max", "trade_low": "min", "trade_close": "last"
}).dropna()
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
r = r.dropna(subset=["regime", "dist", "day", "y"]).copy()
r["event_key"] = r.cohort.astype(str) + "|" + r.event_id.astype(str)

numeric = ["dist", "day"]
categorical = ["direction", "cohort", "regime"]

def fit_base(frame):
    prep = ColumnTransformer([
        ("num", StandardScaler(), numeric),
        ("cat", OneHotEncoder(handle_unknown="ignore"), categorical)
    ])
    model = make_pipeline(prep, LogisticRegression(C=0.1, max_iter=4000))
    model.fit(frame[numeric + categorical], frame.y)
    return model

def metrics(y, p):
    return {
        "auc": roc_auc_score(y, p),
        "brier": brier_score_loss(y, p),
        "logloss": log_loss(y, p, labels=[0, 1]),
        "observed_rate": float(np.mean(y)),
        "predicted_rate": float(np.mean(p))
    }

metric_rows, band_rows, bootstrap_rows = [], [], []
for test_year in [2025, 2026]:
    calibration_year = test_year - 1
    test_start = pd.Timestamp(f"{test_year}-01-01", tz="UTC")
    test_end = pd.Timestamp(f"{test_year + 1}-01-01", tz="UTC")

    # Prior-year calibration predictions are generated quarter-by-quarter.
    # Each quarter's model sees only event starts at least 30d before the quarter.
    calibration_parts = []
    for quarter in range(1, 5):
        q_start = pd.Timestamp(
            f"{calibration_year}-{(quarter - 1) * 3 + 1:02d}-01", tz="UTC")
        q_end = q_start + pd.DateOffset(months=3)
        train_q = r[r.event_start < q_start - pd.Timedelta(days=30)].copy()
        calibration_q = r[
            (r.event_start >= q_start) & (r.event_start < q_end)
        ].copy()
        if (len(train_q) == 0 or train_q.y.nunique() < 2
                or len(calibration_q) == 0):
            continue
        model_q = fit_base(train_q)
        calibration_q["p_oof"] = model_q.predict_proba(
            calibration_q[numeric + categorical])[:, 1]
        calibration_parts.append(calibration_q)

    calibration = (pd.concat(calibration_parts, ignore_index=True)
                   if calibration_parts else r.iloc[0:0].copy())
    train = r[r.event_start < test_start - pd.Timedelta(days=30)].copy()
    test = r[
        (r.event_start >= test_start) & (r.event_start < test_end)
    ].copy()
    max_observation = r.obs_time.max() + pd.Timedelta(days=1)
    test = test[
        test.event_start + pd.Timedelta(days=30) <= max_observation
    ].copy()

    if len(calibration) == 0 or train.y.nunique() < 2:
        print("SKIP", test_year, "insufficient calibration/training data")
        continue

    final_model = fit_base(train)
    p_test_raw = final_model.predict_proba(test[numeric + categorical])[:, 1]
    p_cal_oof = calibration.p_oof.to_numpy()

    # Intercept-only prevalence correction on daily risk rows.
    cal_rate = float(calibration.y.mean())
    cal_pred_rate = float(p_cal_oof.mean())
    shift = (logit(np.clip(cal_rate, 1e-6, 1 - 1e-6))
             - logit(np.clip(cal_pred_rate, 1e-6, 1 - 1e-6)))

    # Platt calibration is fitted only to prior-year forward/OOF predictions.
    platt = LogisticRegression(C=1e5, max_iter=3000)
    platt.fit(logit(np.clip(p_cal_oof, 1e-6, 1 - 1e-6)).reshape(-1, 1),
              calibration.y)
    p_test = {
        "raw": p_test_raw,
        "intercept_only": expit(
            logit(np.clip(p_test_raw, 1e-6, 1 - 1e-6)) + shift),
        "platt": platt.predict_proba(
            logit(np.clip(p_test_raw, 1e-6, 1 - 1e-6)).reshape(-1, 1)
        )[:, 1]
    }

    print(f"YEAR {test_year}: train_events={train.event_key.nunique()}, "
          f"calibration_events={calibration.event_key.nunique()}, "
          f"test_events={test.event_key.nunique()}, test_rows={len(test)}, "
          f"cal_row_rate={cal_rate:.6f}, "
          f"cal_predicted_rate={cal_pred_rate:.6f}")

    y_test = test.y.to_numpy()
    for name, prediction in p_test.items():
        result = metrics(y_test, prediction)
        metric_rows.append({
            "test_year": test_year, "calibration_year": calibration_year,
            "calibration": name, "train_events": train.event_key.nunique(),
            "calibration_events": calibration.event_key.nunique(),
            "calibration_rows": len(calibration),
            "test_events": test.event_key.nunique(), "test_rows": len(test),
            **result
        })

        z = test.copy()
        z["prediction"] = prediction
        z["distance_band"] = pd.cut(
            z.dist, [0, .02, .05, .1, .2, 1],
            labels=["0-2", "2-5", "5-10", "10-20", "20+"],
            right=False, include_lowest=True)
        for band, group in z.groupby("distance_band", observed=True):
            band_rows.append({
                "test_year": test_year, "calibration": name,
                "distance_band": str(band), "rows": len(group),
                "events": group.event_key.nunique(),
                "positive_events": int(group.groupby("event_key").y.max().sum()),
                "observed_rate": group.y.mean(),
                "predicted_rate": group.prediction.mean()
            })

    # Cluster bootstrap: sample event clusters, preserving all rows per event.
    rng = np.random.default_rng(1700 + test_year)
    test_reset = test.reset_index(drop=True)
    cluster_positions = [
        group.index.to_numpy()
        for _, group in test_reset.groupby("event_key")
    ]
    for calibration_name in ["intercept_only", "platt"]:
        delta_brier, delta_logloss = [], []
        for _ in range(2000):
            chosen = rng.integers(0, len(cluster_positions),
                                  size=len(cluster_positions))
            idx = np.concatenate([cluster_positions[j] for j in chosen])
            y_boot = y_test[idx]
            raw_boot = p_test_raw[idx]
            cal_boot = p_test[calibration_name][idx]
            delta_brier.append(
                brier_score_loss(y_boot, cal_boot)
                - brier_score_loss(y_boot, raw_boot))
            delta_logloss.append(
                log_loss(y_boot, cal_boot, labels=[0, 1])
                - log_loss(y_boot, raw_boot, labels=[0, 1]))
        bootstrap_rows.append({
            "test_year": test_year, "calibration_year": calibration_year,
            "calibration": calibration_name,
            "delta_brier_mean": np.mean(delta_brier),
            "delta_brier_ci_low": np.quantile(delta_brier, .025),
            "delta_brier_ci_high": np.quantile(delta_brier, .975),
            "delta_logloss_mean": np.mean(delta_logloss),
            "delta_logloss_ci_low": np.quantile(delta_logloss, .025),
            "delta_logloss_ci_high": np.quantile(delta_logloss, .975)
        })

pd.DataFrame(metric_rows).to_csv(args.output_prefix + "_metrics.csv", index=False)
pd.DataFrame(band_rows).to_csv(args.output_prefix + "_distance_bands.csv", index=False)
pd.DataFrame(bootstrap_rows).to_csv(
    args.output_prefix + "_cluster_bootstrap.csv", index=False)
print("\nMETRICS")
print(pd.DataFrame(metric_rows).to_string(index=False))
print("\nDISTANCE BANDS")
print(pd.DataFrame(band_rows).to_string(index=False))
print("\nEVENT-CLUSTER BOOTSTRAP DELTAS (negative = improvement)")
print(pd.DataFrame(bootstrap_rows).to_string(index=False))
