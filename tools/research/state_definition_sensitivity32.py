#!/usr/bin/env python3
"""Round 32: test path-memory compression under an alternate EMA state definition."""
import argparse
from pathlib import Path
import numpy as np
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
    return log_loss(test.target, prob, labels=classes), balanced_accuracy_score(test.target, pred)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--price-bars", required=True)
    parser.add_argument("--out-dir", default="/tmp/round32")
    args = parser.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    raw = pd.read_csv(args.price_bars, usecols=["timestamp_ms", "trade_close"])
    raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
    raw = raw.set_index("ts").sort_index()
    rules = {"15m": "15min", "1h": "1h", "4h": "4h", "1d": "1D"}
    widths = {"15m": pd.Timedelta(minutes=15), "1h": pd.Timedelta(hours=1),
              "4h": pd.Timedelta(hours=4), "1d": pd.Timedelta(days=1)}
    states = {}
    for timeframe, rule in rules.items():
        bars = raw.trade_close.resample(rule, label="left", closed="left").last().dropna().to_frame("close")
        bars["fast"] = bars.close.ewm(span=10, adjust=False, min_periods=10).mean()
        bars["slow"] = bars.close.ewm(span=30, adjust=False, min_periods=30).mean()
        state = np.where((bars.close > bars.slow) & (bars.fast > bars.slow), "bull",
                 np.where((bars.close < bars.slow) & (bars.fast < bars.slow), "bear", "neutral")).astype(object)
        state[bars[["fast", "slow"]].isna().any(axis=1).to_numpy()] = "unknown"
        states[timeframe] = (bars.index.asi8 + widths[timeframe].value, state)

    anchor_ends, anchor_states = states["4h"]
    rows = []
    for i, timestamp in enumerate(anchor_ends):
        target_index = i + 6  # 24h ahead, six completed 4h bars
        if target_index >= len(anchor_states):
            continue
        row = {"time": pd.Timestamp(timestamp, tz="UTC"),
               "year": pd.Timestamp(timestamp, tz="UTC").year,
               "target": anchor_states[target_index]}
        for timeframe, (ends, values) in states.items():
            j = np.searchsorted(ends, timestamp, side="right") - 1
            row[timeframe] = values[j] if j >= 0 else "unknown"
            row[timeframe + "_prev"] = values[j - 1] if j >= 1 else "unknown"
        rows.append(row)

    data = pd.DataFrame(rows)
    data = data[~data[BASE].eq("unknown").any(axis=1)]
    data = data[data.target != "unknown"].sort_values("time").reset_index(drop=True)
    gaps = data.time.diff().dropna()
    if data.time.duplicated().any() or not gaps.eq(pd.Timedelta(hours=4)).all():
        raise ValueError("expected unique consecutive 4h anchors")
    for lag in range(1, 7):
        data[f"lag{lag}"] = data["4h"].shift(lag).fillna("NO_HISTORY")
    lags = [f"lag{i}" for i in range(1, 7)]
    counts = []
    for state in ("bull", "bear", "neutral"):
        column = f"count_{state}"
        data[column] = data[lags].eq(state).sum(axis=1).astype(str)
        counts.append(column)
    data["seq6"] = data[lags].astype(str).agg(">".join, axis=1)

    specs = {
        "current_only": BASE,
        "lag1": BASE + ["lag1"],
        "lag2": BASE + ["lag1", "lag2"],
        "lag3": BASE + ["lag1", "lag2", "lag3"],
        "full_lags6": BASE + lags,
        "counts6": BASE + counts,
        "ordered_seq6": BASE + ["seq6"],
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

    for phase in range(6):
        thin = data.iloc[phase::6]
        for year in (2025, 2026):
            start = pd.Timestamp(f"{year}-01-01", tz="UTC")
            end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
            train = thin[thin.time + pd.Timedelta(hours=24) < start]
            test = thin[(thin.time >= start) & (thin.time < end)]
            for name in ("current_only", "full_lags6", "counts6", "ordered_seq6"):
                ll, ba = score(train, test, specs[name])
                phases.append(dict(phase=phase, year=year, model=name,
                                   logloss=ll, balanced_accuracy=ba))

    forward_df, phase_df = pd.DataFrame(forward), pd.DataFrame(phases)
    forward_df.to_csv(out / "round32_forward.csv", index=False)
    phase_df.to_csv(out / "round32_nonoverlap.csv", index=False)
    data.to_csv(out / "round32_ema10_30_samples.csv", index=False)
    print("N", len(data), "years", data.year.value_counts().sort_index().to_dict())
    print("\nFORWARD\n", forward_df.to_string(index=False))
    print("\nPHASES\n", phase_df.to_string(index=False))
    for year in (2025, 2026):
        values = forward_df[forward_df.year == year].set_index("model").logloss
        print(f"\nDELTA {year}")
        for name in values.index:
            if name != "current_only":
                print(name, round(values[name] - values["current_only"], 6))
        matrix = phase_df[phase_df.year == year].pivot(index="phase", columns="model", values="logloss")
        print("PHASE DELTA")
        for name in matrix.columns:
            if name != "current_only":
                delta = matrix[name] - matrix["current_only"]
                print(name, round(delta.mean(), 6), int((delta < 0).sum()), "/6",
                      round(delta.min(), 6), round(delta.max(), 6))

if __name__ == "__main__":
    main()
