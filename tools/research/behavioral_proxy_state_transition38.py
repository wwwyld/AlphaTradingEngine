#!/usr/bin/env python3
"""Round 38: test whether price-only behavioral-exposure proxies add to path-memory state forecasts.

These are OHLC-derived proxies, NOT observed investor psychology or actual holder positions.
"""
import argparse
from pathlib import Path
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.impute import SimpleImputer
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import log_loss, balanced_accuracy_score, accuracy_score

RULES = {"15m": "15min", "1h": "1h", "4h": "4h", "1d": "1D"}
WIDTHS = {"15m": pd.Timedelta(minutes=15), "1h": pd.Timedelta(hours=1),
          "4h": pd.Timedelta(hours=4), "1d": pd.Timedelta(days=1)}
CURRENT = list(RULES)
PROXIES = ["underwater_share_30d", "near_cost_density_30d", "drawdown_30d",
           "rebound_30d", "vol_ratio_1d_30d", "return_1d", "return_7d"]


def build_data(path):
    raw = pd.read_csv(path, usecols=["timestamp_ms", "trade_open", "trade_high",
                                     "trade_low", "trade_close"])
    raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
    raw = raw.set_index("ts").sort_index()

    states = {}
    for tf, rule in RULES.items():
        close = raw.trade_close.resample(rule, label="left", closed="left").last().dropna()
        fast = close.ewm(span=20, adjust=False, min_periods=20).mean()
        slow = close.ewm(span=50, adjust=False, min_periods=50).mean()
        state = np.where((close > slow) & (fast > slow), "bull",
                 np.where((close < slow) & (fast < slow), "bear", "neutral")).astype(object)
        state[fast.isna().to_numpy()] = "unknown"
        states[tf] = (close.index.asi8 + WIDTHS[tf].value, state)

    close4h = raw.trade_close.resample("4h", label="left", closed="left").last().dropna()
    bars4h = raw.resample("4h", label="left", closed="left").agg({
        "trade_open": "first", "trade_high": "max",
        "trade_low": "min", "trade_close": "last"}).dropna()
    previous_close = bars4h.trade_close.shift(1)
    true_range = pd.concat([
        bars4h.trade_high - bars4h.trade_low,
        (bars4h.trade_high - previous_close).abs(),
        (bars4h.trade_low - previous_close).abs()], axis=1).max(axis=1)
    atr = true_range.ewm(alpha=1/14, adjust=False, min_periods=14).mean()
    log_return = np.log(close4h / close4h.shift(1))

    underwater, density = [], []
    values, atr_values = close4h.to_numpy(), atr.to_numpy()
    for i, price in enumerate(values):
        if i < 181 or not np.isfinite(atr_values[i]) or price <= 0:
            underwater.append(np.nan)
            density.append(np.nan)
            continue
        history = values[i-180:i]  # strictly prior 180 completed 4h closes
        band = 0.5 * atr_values[i] / price
        underwater.append(np.mean(history > price))
        density.append(np.mean(np.abs(np.log(history / price)) <= band))

    features = pd.DataFrame(index=close4h.index)
    features["underwater_share_30d"] = underwater
    features["near_cost_density_30d"] = density
    features["drawdown_30d"] = close4h / close4h.rolling(180, min_periods=180).max().shift(1) - 1
    features["rebound_30d"] = close4h / close4h.rolling(180, min_periods=180).min().shift(1) - 1
    features["vol_ratio_1d_30d"] = (
        log_return.rolling(6, min_periods=6).std() /
        log_return.rolling(180, min_periods=180).std())
    features["return_1d"] = np.log(close4h / close4h.shift(6))
    features["return_7d"] = np.log(close4h / close4h.shift(42))

    rows = []
    four_hour_ends, four_hour_states = states["4h"]
    state_arrays = {key: value[1] for key, value in states.items()}
    for i, timestamp in enumerate(four_hour_ends):
        target_index = i + 6  # future 24h 4h state
        if target_index >= len(four_hour_states):
            continue
        anchor = pd.Timestamp(timestamp, tz="UTC")
        row = {"time": anchor, "year": anchor.year,
               "target": four_hour_states[target_index]}
        for tf, (ends, array) in states.items():
            j = np.searchsorted(ends, timestamp, side="right") - 1
            row[tf] = array[j] if j >= 0 else "unknown"
        for name in PROXIES:
            row[name] = features.iloc[i][name] if i < len(features) else np.nan
        rows.append(row)

    data = pd.DataFrame(rows).sort_values("time").reset_index(drop=True)
    for lag in range(1, 7):
        data[f"4h_lag{lag}"] = data["4h"].shift(lag).fillna("NO_HISTORY")
    categorical = CURRENT + [f"4h_lag{i}" for i in range(1, 7)]
    data = data[~data[CURRENT].eq("unknown").any(axis=1) & (data.target != "unknown")]
    # Same complete-case sample for baseline and augmented models.
    return data.dropna(subset=PROXIES).copy(), categorical


def evaluate(train, test, categorical, numeric):
    transformers = [("cat", OneHotEncoder(handle_unknown="ignore"), categorical)]
    if numeric:
        transformers.append(("num", make_pipeline(
            SimpleImputer(strategy="median"), StandardScaler()), numeric))
    model = make_pipeline(ColumnTransformer(transformers),
                          LogisticRegression(C=0.5, max_iter=2500))
    columns = categorical + numeric
    model.fit(train[columns], train.target)
    probabilities = model.predict_proba(test[columns])
    classes = model.named_steps["logisticregression"].classes_
    predicted = classes[probabilities.argmax(axis=1)]
    return (log_loss(test.target, probabilities, labels=classes),
            balanced_accuracy_score(test.target, predicted),
            accuracy_score(test.target, predicted))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--price-bars", required=True)
    parser.add_argument("--out-dir", default="/tmp/round38")
    args = parser.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    data, categorical = build_data(args.price_bars)
    results, phases = [], []
    for year in (2025, 2026):
        start = pd.Timestamp(f"{year}-01-01", tz="UTC")
        end = pd.Timestamp(f"{year+1}-01-01", tz="UTC")
        train = data[data.time + pd.Timedelta(hours=24) < start]
        test = data[(data.time >= start) & (data.time < end)]
        for name, numeric in (("path_baseline", []),
                              ("path_plus_behavior_proxies", PROXIES),
                              ("current_plus_proxies", PROXIES)):
            cats = CURRENT if name == "current_plus_proxies" else categorical
            ll, ba, acc = evaluate(train, test, cats, numeric)
            results.append(dict(year=year, model=name, n_train=len(train),
                                n_test=len(test), logloss=ll,
                                balanced_accuracy=ba, accuracy=acc))
        for phase in range(6):
            thin = data.iloc[phase::6]
            phase_train = thin[thin.time + pd.Timedelta(hours=24) < start]
            phase_test = thin[(thin.time >= start) & (thin.time < end)]
            for name, numeric in (("path_baseline", []),
                                  ("path_plus_behavior_proxies", PROXIES)):
                ll, ba, acc = evaluate(phase_train, phase_test, categorical, numeric)
                phases.append(dict(phase=phase, year=year, model=name,
                                   n_test=len(phase_test), logloss=ll,
                                   balanced_accuracy=ba, accuracy=acc))
    result = pd.DataFrame(results)
    phase_result = pd.DataFrame(phases)
    result.to_csv(out / "round38_forward.csv", index=False)
    phase_result.to_csv(out / "round38_phases.csv", index=False)
    print("samples:", len(data))
    print("year counts:", data.year.value_counts().sort_index().to_dict())
    print(result.to_string(index=False))
    for year in (2025, 2026):
        matrix = phase_result[phase_result.year == year].pivot(
            index="phase", columns="model", values="logloss")
        delta = matrix["path_plus_behavior_proxies"] - matrix["path_baseline"]
        print(f"phase {year}: deltas={delta.round(6).tolist()}, "
              f"mean={delta.mean():.6f}, wins={(delta < 0).sum()}/6")


if __name__ == "__main__":
    main()
