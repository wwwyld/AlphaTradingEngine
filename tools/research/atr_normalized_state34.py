#!/usr/bin/env python3
"""Round 34: ATR-normalized distance-to-trend state definition."""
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

def build_states(raw, threshold):
    rules = {"15m": "15min", "1h": "1h", "4h": "4h", "1d": "1D"}
    widths = {"15m": pd.Timedelta(minutes=15), "1h": pd.Timedelta(hours=1),
              "4h": pd.Timedelta(hours=4), "1d": pd.Timedelta(days=1)}
    states = {}
    for timeframe, rule in rules.items():
        bars = raw.resample(rule, label="left", closed="left").agg({
            "trade_open": "first", "trade_high": "max",
            "trade_low": "min", "trade_close": "last"
        }).dropna()
        previous_close = bars.trade_close.shift(1)
        true_range = pd.concat([
            bars.trade_high - bars.trade_low,
            (bars.trade_high - previous_close).abs(),
            (bars.trade_low - previous_close).abs()
        ], axis=1).max(axis=1)
        bars["atr14"] = true_range.ewm(alpha=1/14, adjust=False, min_periods=14).mean()
        bars["ema50"] = bars.trade_close.ewm(span=50, adjust=False, min_periods=50).mean()
        normalized_distance = (bars.trade_close - bars.ema50) / bars.atr14
        state = np.where(normalized_distance > threshold, "bull",
                 np.where(normalized_distance < -threshold, "bear", "neutral")).astype(object)
        state[bars[["atr14", "ema50"]].isna().any(axis=1).to_numpy()] = "unknown"
        states[timeframe] = (bars.index.asi8 + widths[timeframe].value, state)

    anchor_ends, anchor_states = states["4h"]
    rows = []
    for i, timestamp in enumerate(anchor_ends):
        target_index = i + 6
        if target_index >= len(anchor_states):
            continue
        row = {"time": pd.Timestamp(timestamp, tz="UTC"),
               "year": pd.Timestamp(timestamp, tz="UTC").year,
               "target": anchor_states[target_index]}
        for timeframe, (ends, values) in states.items():
            j = np.searchsorted(ends, timestamp, side="right") - 1
            row[timeframe] = values[j] if j >= 0 else "unknown"
        rows.append(row)

    data = pd.DataFrame(rows)
    data = data[~data[BASE].eq("unknown").any(axis=1)]
    data = data[data.target != "unknown"].sort_values("time").reset_index(drop=True)
    for lag in range(1, 7):
        data[f"lag{lag}"] = data["4h"].shift(lag).fillna("NO_HISTORY")
    lags = [f"lag{i}" for i in range(1, 7)]
    for state in ("bull", "bear", "neutral"):
        data[f"count_{state}"] = data[lags].eq(state).sum(axis=1).astype(str)
    data["seq6"] = data[lags].astype(str).agg(">".join, axis=1)
    return data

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
    parser.add_argument("--out-dir", default="/tmp/round34")
    args = parser.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    raw = pd.read_csv(args.price_bars, usecols=[
        "timestamp_ms", "trade_open", "trade_high", "trade_low", "trade_close"])
    raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
    raw = raw.set_index("ts").sort_index()

    specs = {
        "current_only": BASE,
        "lag1": BASE + ["lag1"],
        "lag3": BASE + ["lag1", "lag2", "lag3"],
        "full_lags6": BASE + [f"lag{i}" for i in range(1, 7)],
        "counts6": BASE + [f"count_{s}" for s in ("bull", "bear", "neutral")],
        "ordered_seq6": BASE + ["seq6"],
    }
    results, phases, mixes = [], [], []
    for threshold in (0.5, 1.0):
        data = build_states(raw, threshold)
        data.to_csv(out / f"round34_threshold_{threshold}.csv", index=False)
        for column in BASE + ["target"]:
            mixes.append(dict(
                threshold=threshold, field=column, n=len(data),
                bull_share=(data[column] == "bull").mean(),
                bear_share=(data[column] == "bear").mean(),
                neutral_share=(data[column] == "neutral").mean()))
        for year in (2025, 2026):
            start = pd.Timestamp(f"{year}-01-01", tz="UTC")
            end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
            train = data[data.time + pd.Timedelta(hours=24) < start]
            test = data[(data.time >= start) & (data.time < end)]
            for name, columns in specs.items():
                ll, ba = score(train, test, columns)
                results.append(dict(threshold=threshold, year=year, model=name,
                                    n_train=len(train), n_test=len(test),
                                    logloss=ll, balanced_accuracy=ba))
        for phase in range(6):
            thin = data.iloc[phase::6]
            for year in (2025, 2026):
                start = pd.Timestamp(f"{year}-01-01", tz="UTC")
                end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
                train = thin[thin.time + pd.Timedelta(hours=24) < start]
                test = thin[(thin.time >= start) & (thin.time < end)]
                for name in ("current_only", "full_lags6", "counts6", "ordered_seq6"):
                    ll, ba = score(train, test, specs[name])
                    phases.append(dict(threshold=threshold, phase=phase, year=year,
                                       model=name, logloss=ll, balanced_accuracy=ba))

    result_df, phase_df, mix_df = pd.DataFrame(results), pd.DataFrame(phases), pd.DataFrame(mixes)
    result_df.to_csv(out / "round34_forward.csv", index=False)
    phase_df.to_csv(out / "round34_nonoverlap.csv", index=False)
    mix_df.to_csv(out / "round34_state_mix.csv", index=False)
    print("STATE MIX\n", mix_df.to_string(index=False))
    print("\nFORWARD\n", result_df.to_string(index=False))
    print("\nPHASES\n", phase_df.to_string(index=False))
    for threshold in (0.5, 1.0):
        for year in (2025, 2026):
            values = result_df[(result_df.threshold == threshold) &
                               (result_df.year == year)].set_index("model").logloss
            print(f"\nDELTA {threshold} {year}")
            for name in values.index:
                if name != "current_only":
                    print(name, round(values[name] - values["current_only"], 6))
            matrix = phase_df[(phase_df.threshold == threshold) &
                              (phase_df.year == year)].pivot(
                                  index="phase", columns="model", values="logloss")
            print("PHASE")
            for name in matrix.columns:
                if name != "current_only":
                    delta = matrix[name] - matrix["current_only"]
                    print(name, round(delta.mean(), 6), int((delta < 0).sum()), "/6")

if __name__ == "__main__":
    main()
