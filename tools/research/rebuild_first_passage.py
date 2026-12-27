#!/usr/bin/env python3
"""Rebuild BTC 4h structural-challenge first-passage events from 1m OHLC.

Input: G40_price_bars_1m.csv extracted from GitHub Actions artifact g40-baseline.
No strategy code, account state, mark price, or future data is used for features.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import pandas as pd


def build(input_csv: Path, output_csv: Path) -> pd.DataFrame:
    raw = pd.read_csv(input_csv)
    required = {"timestamp_ms", "trade_open", "trade_high", "trade_low", "trade_close"}
    missing = required - set(raw.columns)
    if missing:
        raise ValueError(f"Missing required columns: {sorted(missing)}")

    raw["dt"] = pd.to_datetime(raw["timestamp_ms"], unit="ms", utc=True)
    raw = raw.set_index("dt").sort_index()
    if raw.index.has_duplicates:
        raise ValueError("Duplicate 1m timestamps")
    if len(raw) > 1 and not (raw.index.to_series().diff().dropna() == pd.Timedelta(minutes=1)).all():
        raise ValueError("1m timestamps are not continuous")

    ohlc = {
        "trade_open": "first",
        "trade_high": "max",
        "trade_low": "min",
        "trade_close": "last",
    }
    h4 = raw.resample("4h", label="left", closed="left").agg(ohlc).dropna()
    d1 = raw.resample("1D", label="left", closed="left").agg(ohlc).dropna()

    # Features available at the event bar close.
    h4["mom18"] = h4["trade_close"] / h4["trade_close"].shift(18) - 1.0
    h4["prev5low"] = h4["trade_low"].shift(1).rolling(5).min()
    h4["prev5high"] = h4["trade_high"].shift(1).rolling(5).max()
    h4["direction"] = np.where(
        h4["mom18"] > 0, "uptrend",
        np.where(h4["mom18"] < 0, "downtrend", "")
    )
    h4["challenge"] = np.where(
        (h4["direction"] == "uptrend") & (h4["trade_close"] < h4["prev5low"]),
        "uptrend_challenge",
        np.where(
            (h4["direction"] == "downtrend") & (h4["trade_close"] > h4["prev5high"]),
            "downtrend_challenge",
            ""
        )
    )

    # At a 4h bar on calendar day D, D-1 is the latest completed daily bar.
    # The five daily bars preceding D-1 are D-2 through D-6: shift(2).
    d1["parent_low"] = d1["trade_low"].shift(2).rolling(5).min()
    d1["parent_high"] = d1["trade_high"].shift(2).rolling(5).max()
    d1["daily_ref_close"] = d1["trade_close"].shift(1)
    h4["day"] = h4.index.floor("D")
    h4 = h4.join(d1[["parent_low", "parent_high", "daily_ref_close"]], on="day")

    # Explicit ATR convention: 14-bar simple mean of True Range.
    previous_close = h4["trade_close"].shift(1)
    true_range = pd.concat(
        [
            h4["trade_high"] - h4["trade_low"],
            (h4["trade_high"] - previous_close).abs(),
            (h4["trade_low"] - previous_close).abs(),
        ],
        axis=1,
    ).max(axis=1)
    h4["atr14_sma"] = true_range.rolling(14).mean()
    h4["er20"] = (
        (h4["trade_close"] - h4["trade_close"].shift(20)).abs()
        / h4["trade_close"].diff().abs().rolling(20).sum()
    )

    candidate_indices = np.flatnonzero(h4["challenge"].to_numpy() != "")
    # Keep valid feature rows and require a complete 42-bar forward observation.
    eligible = [
        i for i in candidate_indices
        if i >= 20
        and i + 42 < len(h4)
        and pd.notna(h4["parent_low"].iloc[i])
        and pd.notna(h4["parent_high"].iloc[i])
        and pd.notna(h4["atr14_sma"].iloc[i])
        and pd.notna(h4["er20"].iloc[i])
    ]

    # Greedy cooldown: next retained event must be at least 42 4h bars later.
    kept: list[int] = []
    last_kept = -10**9
    for i in eligible:
        if i - last_kept >= 42:
            kept.append(i)
            last_kept = i

    records = []
    for i in kept:
        event = h4.iloc[i]
        up = event["challenge"] == "uptrend_challenge"
        local_boundary = event["prev5low"] if up else event["prev5high"]
        trend_boundary = event["prev5high"] if up else event["prev5low"]
        parent_boundary = event["parent_low"] if up else event["parent_high"]
        parent_distance = (
            event["daily_ref_close"] / parent_boundary - 1.0
            if up else parent_boundary / event["daily_ref_close"] - 1.0
        )
        future = h4.iloc[i + 1 : i + 43]

        def first_touch(mask):
            positions = np.flatnonzero(np.asarray(mask))
            if not len(positions):
                return None, None
            j = int(positions[0])
            return j + 1, future.index[j]

        # Each condition is tracked independently. Same-bar triggers remain tied.
        reclaim_mask = (
            future["trade_close"] > local_boundary
            if up else future["trade_close"] < local_boundary
        )
        recovery_mask = (
            future["trade_close"] > trend_boundary
            if up else future["trade_close"] < trend_boundary
        )
        parent_mask = (
            future["trade_close"] < parent_boundary
            if up else future["trade_close"] > parent_boundary
        )
        atr = event["atr14_sma"]
        deep_mask = (
            future["trade_low"] <= event["trade_close"] - 1.5 * atr
            if up else future["trade_high"] >= event["trade_close"] + 1.5 * atr
        )

        a_bar, a_time = first_touch(reclaim_mask)
        d_bar, d_time = first_touch(recovery_mask)
        c_bar, c_time = first_touch(parent_mask)
        b_bar, b_time = first_touch(deep_mask)
        final_label = (
            "C_parent_break" if c_bar is not None else
            "D_trend_recovery" if d_bar is not None else
            "A_reclaim" if a_bar is not None else
            "B_deep_pullback" if b_bar is not None else
            "E_unresolved"
        )

        records.append({
            "event_id": "BTC4H-" + event.name.strftime("%Y%m%dT%H%MZ"),
            "event_time_utc": event.name.isoformat(),
            "bar_index": i,
            "direction": event["challenge"],
            "mom18": event["mom18"],
            "event_close": event["trade_close"],
            "local_boundary": local_boundary,
            "trend_boundary": trend_boundary,
            "parent_boundary": parent_boundary,
            "daily_ref_close": event["daily_ref_close"],
            "parent_distance": parent_distance,
            "atr14_sma": atr,
            "er20": event["er20"],
            "first_reclaim_bar": a_bar,
            "first_reclaim_time_utc": a_time.isoformat() if a_time is not None else "",
            "first_recovery_bar": d_bar,
            "first_recovery_time_utc": d_time.isoformat() if d_time is not None else "",
            "first_parent_break_bar": c_bar,
            "first_parent_break_time_utc": c_time.isoformat() if c_time is not None else "",
            "first_deep_bar": b_bar,
            "first_deep_time_utc": b_time.isoformat() if b_time is not None else "",
            "label_7d_priority_only": final_label,
        })

    result = pd.DataFrame(records)
    output_csv.parent.mkdir(parents=True, exist_ok=True)
    result.to_csv(output_csv, index=False)

    print(f"1m rows: {len(raw):,}; 4h bars: {len(h4):,}; daily bars: {len(d1):,}")
    print(f"raw candidates: {len(candidate_indices)}")
    print(f"eligible candidates (valid features + full 42-bar horizon): {len(eligible)}")
    print(f"retained events after 42-bar cooldown: {len(result)}")
    print("labels (priority-only, not a path sequence):")
    print(result["label_7d_priority_only"].value_counts().to_string())
    print(f"saved: {output_csv}")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True, help="Path to G40_price_bars_1m.csv")
    parser.add_argument(
        "--output", type=Path,
        default=Path("reconstructed-first-passage.csv"),
        help="Output event-level first-passage CSV",
    )
    args = parser.parse_args()
    build(args.input, args.output)
