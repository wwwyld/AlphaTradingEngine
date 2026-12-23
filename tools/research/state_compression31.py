#!/usr/bin/env python3
"""Round 31: compare full 4h lag history with low-dimensional path summaries."""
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

def add_features(data):
    for lag in range(1, 7):
        data[f"lag{lag}"] = data["4h"].shift(lag).fillna("NO_HISTORY")
    lags = [f"lag{i}" for i in range(1, 7)]
    for state in ("bull", "bear", "neutral"):
        data[f"count_{state}"] = data[lags].eq(state).sum(axis=1).astype(str)

    # Count transitions across current state plus six preceding completed bars.
    sequence = data[["4h"] + lags].astype(str)
    data["transition_count6"] = (
        sequence.iloc[:, :-1].to_numpy() != sequence.iloc[:, 1:].to_numpy()
    ).sum(axis=1).astype(str)

    # Current-state run length, capped at seven completed bars.
    run = []
    length = 0
    for i, state in enumerate(data["4h"].astype(str)):
        if i == 0 or state != data["4h"].iloc[i - 1]:
            length = 1
        else:
            length = min(length + 1, 7)
        run.append(str(length))
    data["run_bin"] = run
    data["seq6"] = data[lags].astype(str).agg(">".join, axis=1)
    return data

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--samples", required=True)
    parser.add_argument("--out-dir", default="/tmp/round31")
    args = parser.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    data = pd.read_csv(args.samples)
    data["time"] = pd.to_datetime(data.time, utc=True)
    data = data.sort_values("time").reset_index(drop=True)
    gaps = data.time.diff().dropna()
    if data.time.duplicated().any() or not gaps.eq(pd.Timedelta(hours=4)).all():
        raise ValueError("need unique consecutive 4h anchors")
    data = add_features(data)

    base = BASE
    lags = [f"lag{i}" for i in range(1, 7)]
    counts = [f"count_{state}" for state in ("bull", "bear", "neutral")]
    specs = {
        "current_only": base,
        "full_lags_1_6": base + lags,
        "counts6": base + counts,
        "transition_count6": base + ["transition_count6"],
        "run_length_only": base + ["run_bin"],
        "counts_plus_transitions": base + counts + ["transition_count6"],
        "counts_transitions_run": base + counts + ["transition_count6", "run_bin"],
        "compressed_plus_lag1": base + counts + ["transition_count6", "run_bin", "lag1"],
        "ordered_seq6": base + ["seq6"],
    }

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

    # Six phase offsets yield 24h-spaced sensitivity samples, not independent replications.
    phase_models = ("current_only", "full_lags_1_6", "counts6",
                    "counts_transitions_run", "compressed_plus_lag1", "ordered_seq6")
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
                                   logloss=ll, balanced_accuracy=ba))

    forward_df, phase_df = pd.DataFrame(forward), pd.DataFrame(phases)
    forward_df.to_csv(out / "round31_forward.csv", index=False)
    phase_df.to_csv(out / "round31_nonoverlap.csv", index=False)
    print("N", len(data))
    print("\nFORWARD\n", forward_df.to_string(index=False))
    print("\nPHASES\n", phase_df.to_string(index=False))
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
                print(name, round(delta.mean(), 6), int((delta < 0).sum()), "/6",
                      round(delta.min(), 6), round(delta.max(), 6))

if __name__ == "__main__":
    main()
