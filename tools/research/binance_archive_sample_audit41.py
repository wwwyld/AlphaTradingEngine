#!/usr/bin/env python3
"""Round 41: reproducible local audit for Binance USD-M BTCUSDT archive samples.

Does not infer or silently repair ambiguous historical timestamp semantics.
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
            if kind == "klines":
                df = pd.read_csv(stream, header=None, names=KLINE_COLUMNS)
            else:
                # Metrics and fundingRate archives are header-bearing; retain
                # their native names rather than assuming a versioned schema.
                df = pd.read_csv(stream)
    return df, name


def parse_time(series: pd.Series) -> pd.Series:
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
    lower = {str(c).lower(): c for c in df.columns}
    if kind == "metrics":
        time_col = next((lower[k] for k in ("create_time", "timestamp", "time") if k in lower), None)
    elif kind == "klines":
        time_col = "open_time"
    else:
        time_col = next((lower[k] for k in ("fundingtime", "funding_time", "calc_time", "timestamp", "time") if k in lower), None)
    out = {
        "kind": kind, "provided": True, "path": str(path),
        "archive_member": member, "bytes": path.stat().st_size,
        "sha256": sha256(path), "rows": int(len(df)),
        "columns": [str(c) for c in df.columns],
        "time_column": str(time_col) if time_col is not None else None,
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
    if kind in ("klines", "metrics"):
        delta = parsed.sort_values().diff().dropna().dt.total_seconds()
        out["timestamp_audit"]["interval_seconds_counts"] = {
            str(k): int(v) for k, v in delta.value_counts().head(10).items()
        }
        out["timestamp_audit"]["non_300s_intervals"] = int((delta != 300).sum())
    if kind == "metrics":
        out["timestamp_audit"]["warning"] = (
            "Known historical convention changes have been reported: 2026-06-25 "
            "and 2026-11-16. Do not infer semantics from label range alone; "
            "cross-check each file's metric values against kline flow and OI "
            "reference data before as-of alignment."
        )
    if kind == "funding":
        out["timestamp_audit"]["warning"] = (
            "Funding is an event/settlement series, not a regular 5-minute series. "
            "Keep native header and event timestamps; do not forward-fill before "
            "the settlement information becomes available."
        )
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--metrics-zip", type=Path)
    ap.add_argument("--klines-zip", type=Path)
    ap.add_argument("--funding-zip", type=Path,
                    help="Use monthly fundingRate archive, not a daily path.")
    ap.add_argument("--output", type=Path, default=Path("round41_archive_audit.json"))
    args = ap.parse_args()
    result = {
        "audit_utc": datetime.now(timezone.utc).isoformat(),
        "symbol": "BTCUSDT", "market": "Binance USD-M futures archives",
        "inputs": [
            summarize(args.metrics_zip, "metrics"),
            summarize(args.klines_zip, "klines"),
            summarize(args.funding_zip, "funding"),
        ],
        "interpretation_guardrails": [
            "A valid ZIP/checksum does not prove timestamp semantics or completeness.",
            "Never silently deduplicate, interpolate, shift or forward-fill source rows.",
            "Metrics create_time semantics are not constant across all historical dates; "
            "verify the applicable regime per file before using features.",
            "Funding archives are monthly and funding records are settlement events, "
            "not evenly spaced 5-minute observations.",
            "Kline taker-buy volume is an exchange field; derive taker-sell as total "
            "minus taker-buy only after validating units and nonnegative residuals.",
        ],
    }
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps(result, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
