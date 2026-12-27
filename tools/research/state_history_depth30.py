#!/usr/bin/env python3
"""Round 30: forward-test how many completed 4h state bars are useful memory.

Input is the Round-27 sample table (one row per consecutive completed 4h anchor).
Example:
python tools/research/joint_state_path_validation27.py --price-bars DATA.csv --out-dir /tmp/r27
python tools/research/state_history_depth30.py --samples /tmp/r27/round27_joint_state_samples.csv --out-dir /tmp/r30
"""
import argparse
from pathlib import Path
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import log_loss, balanced_accuracy_score

BASE = ["15m", "1h", "4h", "1d"]

def score(train, test, columns):
    prep = ColumnTransformer([("cat", OneHotEncoder(handle_unknown="ignore"), columns)])
    model = make_pipeline(prep, LogisticRegression(C=0.5, max_iter=3000))
    model.fit(train[columns], train.target)
    prob = model.predict_proba(test[columns])
    classes = model.named_steps["logisticregression"].classes_
    pred = classes[prob.argmax(axis=1)]
    return (log_loss(test.target, prob, labels=classes),
            balanced_accuracy_score(test.target, pred))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--samples", required=True)
    ap.add_argument("--out-dir", default="/tmp/round30")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    data = pd.read_csv(args.samples)
    data["time"] = pd.to_datetime(data.time, utc=True)
    data = data.sort_values("time").reset_index(drop=True)
    if data.time.duplicated().any():
        raise ValueError("duplicate anchor timestamps")
    gaps = data.time.diff().dropna()
    if not gaps.eq(pd.Timedelta(hours=4)).all():
        raise ValueError("samples must be consecutive 4h anchors; refusing misleading row lags")
    if not set(data.target.dropna().unique()).issubset({"bull", "bear", "neutral"}):
        raise ValueError("unexpected target labels")

    # Every lag uses a strictly earlier, completed 4h anchor.
    for lag in range(1, 7):
        data[f"4h_lag{lag}"] = data["4h"].shift(lag).fillna("NO_HISTORY")

    specs = {"current_only": BASE}
    for depth in range(1, 7):
        specs[f"current_plus_lag{depth}"] = BASE + [f"4h_lag{i}" for i in range(1, depth + 1)]

    specs["current_plus_lags_1_2_3_6"] = BASE + [
        f"4h_lag{i}" for i in (1, 2, 3, 6)
    ]
    # A categorical sequence represents the ordered history as one joint state.
    for depth in (2, 3, 4, 6):
        column = f"4h_seq{depth}"
        data[column] = data[[f"4h_lag{i}" for i in range(depth, 0, -1)]].astype(str).agg(">".join, axis=1)
        specs[f"current_plus_seq{depth}"] = BASE + [column]

    forward, phases = [], []
    for year in (2025, 2026):
        start = pd.Timestamp(f"{year}-01-01", tz="UTC")
        end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
        train = data[data.time + pd.Timedelta(hours=24) < start]
        test = data[(data.time >= start) & (data.time < end)]
        for name, columns in specs.items():
            ll, ba = score(train, test, columns)
            forward.append(dict(year=year, model=name, n_train=len(train),
                                n_test=len(test), logloss=ll, balanced_accuracy=ba))

    # Six phase offsets create 24h-spaced sensitivity samples. They are not
    # independent replications and are reported as robustness checks only.
    phase_models = ("current_only", "current_plus_lag1", "current_plus_lag2",
                    "current_plus_lag3", "current_plus_lag6",
                    "current_plus_seq3", "current_plus_seq6")
    for phase in range(6):
        thin = data.iloc[phase::6]
        for year in (2025, 2026):
            start = pd.Timestamp(f"{year}-01-01", tz="UTC")
            end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
            train = thin[thin.time + pd.Timedelta(hours=24) < start]
            test = thin[(thin.time >= start) & (thin.time < end)]
            for name in phase_models:
                ll, ba = score(train, test, specs[name])
                phases.append(dict(phase=phase, year=year, model=name,
                                   n_test=len(test), logloss=ll, balanced_accuracy=ba))

    forward_df = pd.DataFrame(forward)
    phase_df = pd.DataFrame(phases)
    forward_df.to_csv(out / "round30_forward.csv", index=False)
    phase_df.to_csv(out / "round30_nonoverlap.csv", index=False)
    print("SAMPLES", len(data), "YEARS", data.year.value_counts().sort_index().to_dict())
    print("\nFORWARD\n", forward_df.to_string(index=False))
    print("\nNONOVERLAP\n", phase_df.to_string(index=False))
    for year in (2025, 2026):
        values = forward_df[forward_df.year == year].set_index("model").logloss
        print(f"\nDELTA {year} vs current_only")
        for name in values.index:
            if name != "current_only":
                print(name, round(values[name] - values["current_only"], 6))
        matrix = phase_df[phase_df.year == year].pivot(
            index="phase", columns="model", values="logloss")
        print("PHASE MEAN DELTA")
        for name in matrix.columns:
            if name != "current_only":
                delta = matrix[name] - matrix["current_only"]
                print(name, "mean", round(delta.mean(), 6),
                      "wins", int((delta < 0).sum()), "/6",
                      "range", round(delta.min(), 6), round(delta.max(), 6))

if __name__ == "__main__":
    main()
