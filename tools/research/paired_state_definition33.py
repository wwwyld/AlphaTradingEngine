#!/usr/bin/env python3
"""Round 33: paired EMA20/50 vs EMA10/30 state-definition comparison."""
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

def build_states(raw, fast, slow):
    rules = {"15m": "15min", "1h": "1h", "4h": "4h", "1d": "1D"}
    widths = {"15m": pd.Timedelta(minutes=15), "1h": pd.Timedelta(hours=1),
              "4h": pd.Timedelta(hours=4), "1d": pd.Timedelta(days=1)}
    states = {}
    for timeframe, rule in rules.items():
        bars = raw.trade_close.resample(rule, label="left", closed="left").last().dropna().to_frame("close")
        bars["fast"] = bars.close.ewm(span=fast, adjust=False, min_periods=fast).mean()
        bars["slow"] = bars.close.ewm(span=slow, adjust=False, min_periods=slow).mean()
        state = np.where((bars.close > bars.slow) & (bars.fast > bars.slow), "bull",
                 np.where((bars.close < bars.slow) & (bars.fast < bars.slow), "bear", "neutral")).astype(object)
        state[bars[["fast", "slow"]].isna().any(axis=1).to_numpy()] = "unknown"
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
    parser.add_argument("--out-dir", default="/tmp/round33")
    args = parser.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    raw = pd.read_csv(args.price_bars, usecols=["timestamp_ms", "trade_close"])
    raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
    raw = raw.set_index("ts").sort_index()

    ema20 = build_states(raw, 20, 50)
    ema10 = build_states(raw, 10, 30)
    common = sorted(set(ema20.time).intersection(ema10.time))
    ema20 = ema20[ema20.time.isin(common)].sort_values("time").reset_index(drop=True)
    ema10 = ema10[ema10.time.isin(common)].sort_values("time").reset_index(drop=True)
    if not ema20.time.equals(ema10.time):
        raise ValueError("timestamp alignment failed")

    agreement = []
    for column in BASE + ["target"]:
        mask_all = ema20[column].to_numpy() == ema10[column].to_numpy()
        agreement.append(dict(year="all", field=column, n=len(common), agreement=float(mask_all.mean())))
        for year in (2024, 2025, 2026):
            mask = ema20.year.to_numpy() == year
            same = ema20.loc[mask, column].to_numpy() == ema10.loc[mask, column].to_numpy()
            agreement.append(dict(year=year, field=column, n=int(mask.sum()), agreement=float(same.mean())))
    pd.DataFrame(agreement).to_csv(out / "round33_state_agreement.csv", index=False)

    specs = {
        "current_only": BASE,
        "lag1": BASE + ["lag1"],
        "lag2": BASE + ["lag1", "lag2"],
        "lag3": BASE + ["lag1", "lag2", "lag3"],
        "full_lags6": BASE + [f"lag{i}" for i in range(1, 7)],
        "counts6": BASE + [f"count_{s}" for s in ("bull", "bear", "neutral")],
        "ordered_seq6": BASE + ["seq6"],
    }
    forward, phases = [], []
    for definition, data in (("ema20_50", ema20), ("ema10_30", ema10)):
        for year in (2025, 2026):
            start = pd.Timestamp(f"{year}-01-01", tz="UTC")
            end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
            train = data[data.time + pd.Timedelta(hours=24) < start]
            test = data[(data.time >= start) & (data.time < end)]
            for name, columns in specs.items():
                ll, ba = score(train, test, columns)
                forward.append(dict(definition=definition, year=year, model=name,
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
                    phases.append(dict(definition=definition, phase=phase, year=year,
                                       model=name, logloss=ll, balanced_accuracy=ba))

    forward_df, phase_df = pd.DataFrame(forward), pd.DataFrame(phases)
    forward_df.to_csv(out / "round33_paired_forward.csv", index=False)
    phase_df.to_csv(out / "round33_paired_nonoverlap.csv", index=False)
    ema20.to_csv(out / "round33_ema20_50_common.csv", index=False)
    ema10.to_csv(out / "round33_ema10_30_common.csv", index=False)
    print("COMMON", len(common), "years", ema20.year.value_counts().sort_index().to_dict())
    print("\nAGREEMENT\n", pd.DataFrame(agreement).to_string(index=False))
    print("\nFORWARD\n", forward_df.to_string(index=False))
    print("\nPHASES\n", phase_df.to_string(index=False))
    for definition in ("ema20_50", "ema10_30"):
        for year in (2025, 2026):
            values = forward_df[(forward_df.definition == definition) &
                                (forward_df.year == year)].set_index("model").logloss
            print(f"\nDELTA {definition} {year}")
            for name in values.index:
                if name != "current_only":
                    print(name, round(values[name] - values["current_only"], 6))

if __name__ == "__main__":
    main()
