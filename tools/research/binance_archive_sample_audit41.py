#!/usr/bin/env python3
"""Round 41: reproducible local audit for Binance USD-M BTCUSDT archive samples.

The script deliberately does not infer the meaning of ambiguous metrics timestamps.
It records file hashes, schemas, row counts, timestamp gaps and duplicate keys.
"""
from __future__ import annotations
import argparse, hashlib, json, zipfile
from pathlib import Path
from datetime import datetime, timezone
import pandas as pd

KLINE_COLUMNS = [
    "open_time", "open", "high", "low", "close", "volume", "close_time",
    "quote_asset_volume", "number_of_trades", "taker_buy_base_asset_volume",
    "taker_buy_quote_asset_volume", "ignore"
]
FUNDING_COLUMNS = ["symbol", "funding_time", "funding_rate", "mark_price"]


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def read_archive(path: Path, kind: str) -> tuple[pd.DataFrame, str]:
    with zipfile.ZipFile(path) as zf:
        names = [n for n in zf.namelist() if n.lower().endswith((".csv", ".txt"))]
        if len(names) != 1:
            raise ValueError(f"{path}: expected exactly one CSV/TXT member, got {names}")
        name = names[0]
        with zf.open(name) as stream:
            if kind == "metrics":
                df = pd.read_csv(stream)
            elif kind == "klines":
                df = pd.read_csv(stream, header=None, names=KLINE_COLUMNS)
            elif kind == "funding":
                df = pd.read_csv(stream, header=None, names=FUNDING_COLUMNS)
            else:
                raise ValueError(kind)
    return df, name


def parse_time(series: pd.Series) -> pd.Series:
    # Preserve the original values in the source archive; parse a separate UTC view.
    if pd.api.types.is_numeric_dtype(series):
        numeric = pd.to_numeric(series, errors="coerce")
        unit = "us" if numeric.dropna().median() > 10**14 else "ms"
        return pd.to_datetime(numeric, unit=unit, utc=True, errors="coerce")
    return pd.to_datetime(series, utc=True, errors="coerce")


def summarize(path: Path | None, kind: str) -> dict:
    if path is None:
        return {"kind": kind, "provided": False}
    if not path.exists():
        raise FileNotFoundError(path)
    df, member = read_archive(path, kind)
    if kind == "metrics":
        candidates = [c for c in df.columns if c.lower() in ("create_time", "timestamp", "time")]
        time_col = candidates[0] if candidates else None
    elif kind == "klines":
        time_col = "open_time"
    else:
        time_col = "funding_time"
    out = {
        "kind": kind, "provided": True, "path": str(path),
        "archive_member": member, "bytes": path.stat().st_size,
        "sha256": sha256(path), "rows": int(len(df)),
        "columns": [str(c) for c in df.columns],
        "time_column": time_col,
    }
    if time_col is None:
        out["timestamp_audit"] = "NO_RECOGNIZED_TIME_COLUMN"
        return out
    parsed = parse_time(df[time_col])
    valid = parsed.dropna().sort_values()
    duplicated = int(parsed.duplicated(keep=False).sum())
    out["timestamp_audit"] = {
        "parse_failures": int(parsed.isna().sum()),
        "duplicate_rows_in_duplicate_timestamps": duplicated,
        "first_utc": valid.iloc[0].isoformat() if len(valid) else None,
        "last_utc": valid.iloc[-1].isoformat() if len(valid) else None,
    }
    if kind == "klines":
        delta = parsed.sort_values().diff().dropna().dt.total_seconds()
        out["timestamp_audit"]["interval_seconds_counts"] = {
            str(k): int(v) for k, v in delta.value_counts().head(10).items()
        }
        out["timestamp_audit"]["non_300s_intervals"] = int((delta != 300).sum())
        out["timestamp_audit"]["expected_rows_for_full_day_5m"] = 288
    elif kind == "metrics":
        delta = parsed.sort_values().diff().dropna().dt.total_seconds()
        out["timestamp_audit"]["interval_seconds_counts"] = {
            str(k): int(v) for k, v in delta.value_counts().head(10).items()
        }
        out["timestamp_audit"]["non_300s_intervals"] = int((delta != 300).sum())
        out["timestamp_audit"]["warning"] = (
            "Do not shift or relabel create_time until Binance's effective-dated "
            "observation-time semantics are established."
        )
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--metrics-zip", type=Path)
    ap.add_argument("--klines-zip", type=Path)
    ap.add_argument("--funding-zip", type=Path)
    ap.add_argument("--output", type=Path, default=Path("round41_archive_audit.json"))
    args = ap.parse_args()
    result = {
        "audit_utc": datetime.now(timezone.utc).isoformat(),
        "symbol": "BTCUSDT", "market": "Binance USD-M perpetual/futures archives",
        "inputs": [
            summarize(args.metrics_zip, "metrics"),
            summarize(args.klines_zip, "klines"),
            summarize(args.funding_zip, "funding"),
        ],
        "interpretation_guardrails": [
            "A valid ZIP/checksum does not prove timestamp semantics or completeness.",
            "Never silently deduplicate, interpolate, shift or forward-fill source rows.",
            "Metrics create_time semantics must be documented before causal/as-of alignment.",
            "Funding rows are settlement events, not evenly spaced 5-minute observations.",
            "Kline taker-buy volume is an exchange field; derive taker-sell as total minus taker-buy only after validating units and nonnegative residuals.",
        ],
    }
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps(result, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
