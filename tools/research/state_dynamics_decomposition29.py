#!/usr/bin/env python3
"""Round 29: decompose 4h path memory into transition and state-duration features.

First reproduce the Round-27 sample file, then run this script:
python tools/research/joint_state_path_validation27.py --price-bars DATA.csv --out-dir /tmp/r27
python tools/research/state_dynamics_decomposition29.py --samples /tmp/r27/round27_joint_state_samples.csv --out-dir /tmp/r29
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

def add_dynamics(data):
    data = data.sort_values("time").copy()
    state = data["4h"].astype(str).to_numpy()
    run = [1] * len(state)
    for i in range(1, len(state)):
        run[i] = min(run[i-1] + 1, 64) if state[i] == state[i-1] else 1
    data["4h_run_bars"] = run
    data["4h_run_bin"] = pd.cut(
        data["4h_run_bars"], bins=[0,1,2,3,7,15,31,64],
        labels=["1","2","3","4-7","8-15","16-31","32-64"]
    ).astype(str)
    data["4h_transition"] = data["4h_prev"].astype(str) + "->" + data["4h"].astype(str)
    return data

def evaluate(train, test, columns):
    prep = ColumnTransformer([("cat", OneHotEncoder(handle_unknown="ignore"), columns)])
    model = make_pipeline(prep, LogisticRegression(C=0.5, max_iter=2000))
    model.fit(train[columns], train.target)
    prob = model.predict_proba(test[columns])
    classes = model.named_steps["logisticregression"].classes_
    pred = classes[prob.argmax(axis=1)]
    return (log_loss(test.target, prob, labels=classes),
            balanced_accuracy_score(test.target, pred), model)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--samples", required=True)
    ap.add_argument("--out-dir", default="/tmp/round29")
    args = ap.parse_args()
    out = Path(args.out_dir); out.mkdir(parents=True, exist_ok=True)
    data = pd.read_csv(args.samples)
    data["time"] = pd.to_datetime(data.time, utc=True)
    data = add_dynamics(data)
    specs = {
        "all_current": BASE,
        "current_plus_4h_prev": BASE + ["4h_prev"],
        "current_plus_4h_transition": BASE + ["4h_transition"],
        "current_plus_4h_duration_bin": BASE + ["4h_run_bin"],
        "current_plus_prev_and_duration": BASE + ["4h_prev", "4h_run_bin"],
        "current_plus_duration_numeric": BASE + ["4h_run_bars"],
    }
    summary, monthly, nonoverlap = [], [], []
    for year in (2025, 2026):
        start = pd.Timestamp(f"{year}-01-01", tz="UTC")
        end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
        train = data[data.time + pd.Timedelta(hours=24) < start]
        test = data[(data.time >= start) & (data.time < end)]
        for name, cols in specs.items():
            ll, ba, model = evaluate(train, test, cols)
            summary.append(dict(year=year, model=name, n_train=len(train), n_test=len(test),
                                logloss=ll, balanced_accuracy=ba))
            for month, part in test.groupby(test.time.dt.to_period("M")):
                prob = model.predict_proba(part[cols])
                classes = model.named_steps["logisticregression"].classes_
                monthly.append(dict(year=year, month=str(month), model=name, n=len(part),
                    logloss=log_loss(part.target, prob, labels=classes),
                    balanced_accuracy=balanced_accuracy_score(part.target, classes[prob.argmax(axis=1)])))
    # Six 24h-spaced phase offsets; these are sensitivity slices, not independent replications.
    for phase in range(6):
        thin = data.iloc[phase::6]
        for year in (2025, 2026):
            start = pd.Timestamp(f"{year}-01-01", tz="UTC")
            end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
            train = thin[thin.time + pd.Timedelta(hours=24) < start]
            test = thin[(thin.time >= start) & (thin.time < end)]
            for name in ("all_current", "current_plus_4h_prev",
                         "current_plus_4h_duration_bin", "current_plus_prev_and_duration"):
                ll, ba, _ = evaluate(train, test, specs[name])
                nonoverlap.append(dict(phase=phase, year=year, model=name, n_train=len(train),
                                       n_test=len(test), logloss=ll, balanced_accuracy=ba))
    pd.DataFrame(summary).to_csv(out/"round29_model_comparison.csv", index=False)
    pd.DataFrame(monthly).to_csv(out/"round29_monthly.csv", index=False)
    pd.DataFrame(nonoverlap).to_csv(out/"round29_nonoverlap.csv", index=False)
    print("SAMPLES", len(data), "YEARS", data.year.value_counts().sort_index().to_dict())
    print(pd.DataFrame(summary).to_string(index=False))
    print(pd.DataFrame(nonoverlap).to_string(index=False))
    print("DURATION BINS", data["4h_run_bin"].value_counts().sort_index().to_dict())

if __name__ == "__main__":
    main()
