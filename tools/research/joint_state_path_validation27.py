#!/usr/bin/env python3
"""Round 27: forward-time joint multi-timeframe state and path-memory test."""
import argparse
from pathlib import Path
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import log_loss, accuracy_score, balanced_accuracy_score, f1_score


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--price-bars", required=True)
    ap.add_argument("--out-dir", default="/tmp/round27")
    ap.add_argument("--fast-ema", type=int, default=20)
    ap.add_argument("--slow-ema", type=int, default=50)
    ap.add_argument("--target-hours", type=int, default=24)
    args = ap.parse_args()
    if not 0 < args.fast_ema < args.slow_ema:
        raise ValueError("Require 0 < fast-ema < slow-ema")
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    raw = pd.read_csv(args.price_bars, usecols=["timestamp_ms", "trade_close"])
    raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
    raw = raw.set_index("ts").sort_index()
    rules = {"15m": "15min", "1h": "1h", "4h": "4h", "1d": "1D"}
    widths = {"15m": pd.Timedelta(minutes=15), "1h": pd.Timedelta(hours=1),
              "4h": pd.Timedelta(hours=4), "1d": pd.Timedelta(days=1)}
    states = {}
    for tf, rule in rules.items():
        bars = raw.trade_close.resample(rule, label="left", closed="left").last().dropna().to_frame("close")
        bars["fast"] = bars.close.ewm(span=args.fast_ema, adjust=False, min_periods=args.fast_ema).mean()
        bars["slow"] = bars.close.ewm(span=args.slow_ema, adjust=False, min_periods=args.slow_ema).mean()
        state = np.where((bars.close > bars.slow) & (bars.fast > bars.slow), "bull",
                np.where((bars.close < bars.slow) & (bars.fast < bars.slow), "bear", "neutral")).astype(object)
        state[bars[["fast", "slow"]].isna().any(axis=1).to_numpy()] = "unknown"
        states[tf] = (bars.index.asi8 + widths[tf].value, state)
    anchor_times, anchor_states = states["4h"]
    horizon_bars = args.target_hours // 4
    if horizon_bars < 1 or args.target_hours % 4:
        raise ValueError("target-hours must be a positive multiple of 4")
    rows = []
    for i, t in enumerate(anchor_times):
        target_i = i + horizon_bars
        if target_i >= len(anchor_states):
            continue
        row = {"time": pd.Timestamp(t, tz="UTC"), "year": pd.Timestamp(t, tz="UTC").year,
               "target": anchor_states[target_i]}
        for tf, (ends, values) in states.items():
            j = np.searchsorted(ends, t, side="right") - 1
            row[tf] = values[j] if j >= 0 else "unknown"
            row[tf + "_prev"] = values[j - 1] if j >= 1 else "unknown"
        rows.append(row)
    data = pd.DataFrame(rows)
    current_cols = list(rules)
    path_cols = current_cols + [tf + "_prev" for tf in rules]
    data = data[~data[current_cols].eq("unknown").any(axis=1)]
    data = data[data.target != "unknown"].copy()
    data.to_csv(out / "round27_joint_state_samples.csv", index=False)
    model_sets = {"parent_only": ["4h", "1d"], "all_scales": current_cols,
                  "all_scales_with_path": path_cols}
    results = []
    for year in (2025, 2026):
        start = pd.Timestamp(f"{year}-01-01", tz="UTC")
        end = pd.Timestamp(f"{year + 1}-01-01", tz="UTC")
        times = pd.to_datetime(data.time, utc=True)
        train = data[times + pd.Timedelta(hours=args.target_hours) < start]
        test = data[(times >= start) & (times < end)]
        for model_name, cols in model_sets.items():
            transformer = ColumnTransformer([("categorical", OneHotEncoder(handle_unknown="ignore"), cols)])
            model = make_pipeline(transformer, LogisticRegression(C=0.5, max_iter=1500))
            model.fit(train[cols], train.target)
            probabilities = model.predict_proba(test[cols])
            classes = model.named_steps["logisticregression"].classes_
            predicted = classes[np.argmax(probabilities, axis=1)]
            results.append({"year": year, "model": model_name, "n_train": len(train), "n_test": len(test),
                "logloss": log_loss(test.target, probabilities, labels=classes),
                "accuracy": accuracy_score(test.target, predicted),
                "balanced_accuracy": balanced_accuracy_score(test.target, predicted),
                "macro_f1": f1_score(test.target, predicted, average="macro"),
                "test_class_counts": test.target.value_counts().to_dict()})
    result = pd.DataFrame(results)
    result.to_csv(out / "round27_model_comparison.csv", index=False)
    print("samples:", len(data))
    print("year counts:", data.year.value_counts().sort_index().to_dict())
    print(result.to_string(index=False))


if __name__ == "__main__":
    main()
