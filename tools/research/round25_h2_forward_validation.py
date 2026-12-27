#!/usr/bin/env python3
"""Round 25: forward-time event-level risk ranking for the H2 cohort.

Inputs: fresh23final_panel.csv and G40_price_bars_1m.csv from Round 23.
Outputs: round25_event_features.csv, round25_summary.json, round25_distance_bins.csv.
No strategy code or trading rules are modified.
"""
from pathlib import Path
import argparse
import json
import numpy as np
import pandas as pd
from sklearn.pipeline import make_pipeline
from sklearn.impute import SimpleImputer
from sklearn.preprocessing import StandardScaler
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss, average_precision_score


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data-dir", default="/tmp/round23")
    ap.add_argument("--out-dir", default=None)
    ap.add_argument("--bootstrap", type=int, default=5000)
    args = ap.parse_args()
    data = Path(args.data_dir)
    out = Path(args.out_dir) if args.out_dir else data
    out.mkdir(parents=True, exist_ok=True)

    panel = pd.read_csv(data / "fresh23final_panel.csv")
    panel = panel[panel.cohort.eq("H2")].copy()
    panel["timestamp"] = pd.to_datetime(panel.timestamp, utc=True)
    panel["obs_timestamp"] = pd.to_datetime(panel.obs_timestamp, utc=True)

    # Use only the previous fully completed UTC daily candle for regime.
    bars = pd.read_csv(data / "G40_price_bars_1m.csv",
                       usecols=["timestamp_ms", "trade_close"])
    bars["ts"] = pd.to_datetime(bars.timestamp_ms, unit="ms", utc=True)
    daily = bars.set_index("ts").trade_close.resample("1D").last().dropna().to_frame("close")
    daily["ema200"] = daily.close.ewm(span=200, adjust=False, min_periods=200).mean()
    daily["ema_slope"] = daily.ema200.diff()

    def regime(ts):
        prev = ts.floor("D") - pd.Timedelta(days=1)
        if prev not in daily.index or pd.isna(daily.loc[prev, "ema200"]):
            return "unknown"
        close, ema, slope = daily.loc[prev, ["close", "ema200", "ema_slope"]]
        if close > ema and slope > 0:
            return "bull"
        if close < ema and slope < 0:
            return "bear"
        return "transition"

    event_rows = []
    for event_id, group in panel.groupby("event_id", sort=False):
        group = group.sort_values("day")
        first = group.iloc[0]
        start = first.timestamp
        event_rows.append({
            "event_id": event_id, "start": start, "year": start.year,
            "direction": first.direction, "dist0": float(first.dist),
            "atr_dist0": float(first.distance_atr), "atr0": float(first.atr14),
            "positive": int(group.y.max()), "risk_rows": len(group),
            "regime": regime(start)
        })
    events = pd.DataFrame(event_rows).sort_values("start").reset_index(drop=True)
    events.to_csv(out / "round25_event_features.csv", index=False)

    feature_sets = {
        "distance_only": ["dist0"],
        "distance_direction_regime": ["dist0", "direction", "regime"],
        "distance_direction_regime_atr": ["dist0", "direction", "regime", "atr_dist0"]
    }
    folds = []
    for year in (2025, 2026):
        test_start = pd.Timestamp(f"{year}-01-01", tz="UTC")
        test_end = pd.Timestamp(f"{year + 1}-01-01", tz="UTC")
        # Require label maturity plus an additional 30-day purge gap.
        train = events[(events.start + pd.Timedelta(days=30)) <
                       (test_start - pd.Timedelta(days=30))]
        test = events[(events.start >= test_start) & (events.start < test_end)]
        fold = {
            "year": year, "n_train": len(train),
            "train_positive": int(train.positive.sum()),
            "n_test": len(test), "test_positive": int(test.positive.sum()),
            "test_negative": int((1 - test.positive).sum())
        }
        for name, columns in feature_sets.items():
            if (len(train) < 15 or train.positive.nunique() < 2 or
                    len(test) < 3 or test.positive.nunique() < 2):
                fold[name] = {"status": "not_evaluable_insufficient_events_or_class"}
                continue
            categorical = [c for c in columns if train[c].dtype == "object"]
            x_train = pd.get_dummies(train[columns], columns=categorical, dtype=float)
            x_test = pd.get_dummies(test[columns], columns=categorical, dtype=float)
            x_test = x_test.reindex(columns=x_train.columns, fill_value=0)
            model = make_pipeline(
                SimpleImputer(strategy="median"), StandardScaler(),
                LogisticRegression(C=0.5, max_iter=2000)
            )
            model.fit(x_train, train.positive)
            prediction = model.predict_proba(x_test)[:, 1]
            fold[name] = {
                "auc": float(roc_auc_score(test.positive, prediction)),
                "brier": float(brier_score_loss(test.positive, prediction)),
                "logloss": float(log_loss(test.positive, prediction, labels=[0, 1])),
                "average_precision": float(average_precision_score(test.positive, prediction)),
                "mean_prediction": float(prediction.mean()),
                "observed_rate": float(test.positive.mean())
            }

        if len(train) and test.positive.nunique() == 2:
            prevalence = float(train.positive.mean())
            fold["training_prevalence_baseline"] = {
                "brier": float(brier_score_loss(
                    test.positive, np.full(len(test), prevalence))),
                "logloss": float(log_loss(
                    test.positive, np.full(len(test), prevalence), labels=[0, 1])),
                "predicted_rate": prevalence
            }
            primary = make_pipeline(
                SimpleImputer(strategy="median"), StandardScaler(),
                LogisticRegression(C=0.5, max_iter=2000)
            ).fit(train[["dist0"]].to_numpy(), train.positive)
            prediction = primary.predict_proba(test[["dist0"]].to_numpy())[:, 1]
            rng = np.random.default_rng(2500 + year)
            aucs = []
            for _ in range(args.bootstrap):
                index = rng.integers(0, len(test), len(test))
                labels = test.positive.to_numpy()[index]
                if np.unique(labels).size == 2:
                    aucs.append(roc_auc_score(labels, prediction[index]))
            fold["distance_only_auc_event_bootstrap_95"] = (
                [float(np.quantile(aucs, 0.025)), float(np.quantile(aucs, 0.975))]
                if aucs else None
            )
        folds.append(fold)

    bins = pd.cut(panel.distance_atr, [-np.inf, 1, 2, 4, 8, np.inf],
                  labels=["<=1 ATR", "1-2 ATR", "2-4 ATR", "4-8 ATR", ">8 ATR"])
    distance = panel.groupby(bins, observed=False).agg(
        risk_rows=("y", "size"), positive_rows=("y", "sum"),
        row_weighted_rate=("y", "mean"), events=("event_id", "nunique")
    ).reset_index()
    distance.to_csv(out / "round25_distance_bins.csv", index=False)

    summary = {
        "n_events": int(len(events)),
        "positive_events": int(events.positive.sum()),
        "event_rate": float(events.positive.mean()),
        "regime_counts": {str(k): int(v) for k, v in events.regime.value_counts().items()},
        "year_counts": {
            str(year): {"n": int(group.positive.size),
                        "positive": int(group.positive.sum())}
            for year, group in events.groupby("year")
        },
        "folds": folds,
        "distance_bins": distance.to_dict(orient="records"),
        "limitations": [
            "H2 event selection is conditional on the Round 23 event definition.",
            "Event windows may overlap in calendar time.",
            "Risk rows within an event are dependent and subject to informative censoring.",
            "Small forward test samples do not establish stable calibration."
        ]
    }
    (out / "round25_summary.json").write_text(
        json.dumps(summary, indent=2, default=str))
    print(json.dumps(summary, indent=2, default=str))


if __name__ == "__main__":
    main()
