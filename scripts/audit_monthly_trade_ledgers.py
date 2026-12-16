#!/usr/bin/env python3
"""Audit G8-G12 trade ledgers and emit a deduplicated UTC monthly report."""
from __future__ import annotations

import argparse
import csv
from collections import defaultdict
from datetime import datetime, timezone
from decimal import Decimal, InvalidOperation
from pathlib import Path
from typing import Dict, List, Tuple

GROUP_FILES = {
    "G8": "G8_matrix_pullback_only_trades.csv",
    "G9": "G9_matrix_breakout_only_trades.csv",
    "G10": "G10_matrix_combined_only_trades.csv",
    "G11": "G11_long_pullback_short_breakout_trades.csv",
    "G12": "G12_long_breakout_short_pullback_trades.csv",
}
REQUIRED = {
    "group", "position_id", "sleeve", "side", "entry_time_ms", "exit_time_ms",
    "quantity", "entry_price", "exit_price", "gross_pnl_usdt", "fees_usdt",
    "funding_usdt", "net_pnl_usdt", "total_slippage_usdt", "exit_reason",
}
GRID_FINGERPRINT = (
    "sleeve", "side", "entry_time_ms", "exit_time_ms", "quantity",
    "entry_price", "exit_price", "gross_pnl_usdt", "fees_usdt",
    "funding_usdt", "net_pnl_usdt", "total_slippage_usdt", "exit_reason",
)
MONEY_FIELDS = ("gross_pnl_usdt", "fees_usdt", "funding_usdt",
                "net_pnl_usdt", "total_slippage_usdt")


def dec(value: str, field: str, row_number: int) -> Decimal:
    try:
        result = Decimal(value)
    except (InvalidOperation, TypeError):
        raise ValueError(f"row {row_number}: invalid {field}={value!r}")
    if not result.is_finite():
        raise ValueError(f"row {row_number}: non-finite {field}={value!r}")
    return result


def load_trades(path: Path) -> List[dict]:
    with path.open("r", newline="", encoding="utf-8-sig") as handle:
        reader = csv.DictReader(handle)
        missing = REQUIRED - set(reader.fieldnames or [])
        if missing:
            raise ValueError(f"{path}: missing columns: {sorted(missing)}")
        rows = []
        for number, row in enumerate(reader, start=2):
            entry_ms = int(row["entry_time_ms"])
            exit_ms = int(row["exit_time_ms"])
            if exit_ms < entry_ms:
                raise ValueError(f"{path}: row {number}: exit precedes entry")
            row["_month"] = datetime.fromtimestamp(
                exit_ms / 1000, tz=timezone.utc
            ).strftime("%Y-%m")
            for field in MONEY_FIELDS:
                row["_" + field] = dec(row[field], field, number)
            expected = (row["_gross_pnl_usdt"] - row["_fees_usdt"]
                        + row["_funding_usdt"])
            if abs(expected - row["_net_pnl_usdt"]) > Decimal("0.00001"):
                raise ValueError(
                    f"{path}: row {number}: net PnL mismatch; "
                    f"expected {expected}, got {row['_net_pnl_usdt']}"
                )
            rows.append(row)
    return rows


def fingerprint(row: dict) -> Tuple[str, ...]:
    return tuple(row[field] for field in GRID_FINGERPRINT)


def audit_shared_grid(rows_by_group: Dict[str, List[dict]]) -> Tuple[int, Decimal]:
    baseline_group = next(iter(rows_by_group))
    baseline = sorted(
        fingerprint(row) for row in rows_by_group[baseline_group]
        if row["sleeve"] == "dynamic_grid"
    )
    if not baseline:
        raise ValueError(f"{baseline_group}: no dynamic_grid rows to compare")
    for group, rows in rows_by_group.items():
        current = sorted(
            fingerprint(row) for row in rows
            if row["sleeve"] == "dynamic_grid"
        )
        if current != baseline:
            raise ValueError(
                f"shared grid ledger differs: {baseline_group} vs {group}"
            )
    shared = [row for row in rows_by_group[baseline_group]
              if row["sleeve"] == "dynamic_grid"]
    return len(shared), sum(
        (row["_net_pnl_usdt"] for row in shared), Decimal("0")
    )


def write_monthly(rows_by_group: Dict[str, List[dict]], output_dir: Path) -> Path:
    totals = defaultdict(lambda: {
        "trades": 0, **{field: Decimal("0") for field in MONEY_FIELDS}
    })
    # Trend rows remain group-specific. The identical grid ledger is included
    # exactly once under the explicit SHARED_GRID scope.
    for group, rows in rows_by_group.items():
        for row in rows:
            if row["sleeve"] == "dynamic_grid":
                continue
            add_row(totals, group, row)
    first_group = next(iter(rows_by_group))
    for row in rows_by_group[first_group]:
        if row["sleeve"] == "dynamic_grid":
            add_row(totals, "SHARED_GRID", row)

    output_dir.mkdir(parents=True, exist_ok=True)
    path = output_dir / "monthly_trade_attribution.csv"
    columns = ["scope", "month_utc", "sleeve", "side", "trades",
               *MONEY_FIELDS]
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=columns)
        writer.writeheader()
        for (scope, month, sleeve, side), item in sorted(totals.items()):
            result = {"scope": scope, "month_utc": month, "sleeve": sleeve,
                      "side": side, "trades": item["trades"]}
            result.update({field: format(item[field], "f")
                           for field in MONEY_FIELDS})
            writer.writerow(result)
    return path


def add_row(totals: dict, scope: str, row: dict) -> None:
    item = totals[(scope, row["_month"], row["sleeve"], row["side"])]
    item["trades"] += 1
    for field in MONEY_FIELDS:
        item[field] += row["_" + field]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trades-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()

    rows_by_group = {}
    for group, filename in GROUP_FILES.items():
        path = args.trades_dir / filename
        if not path.is_file():
            raise FileNotFoundError(path)
        rows_by_group[group] = load_trades(path)

    grid_count, grid_net = audit_shared_grid(rows_by_group)
    report = write_monthly(rows_by_group, args.output_dir)
    print("PASS: G8-G12 shared dynamic_grid economic rows match exactly")
    print(f"shared_grid_trades={grid_count}")
    print(f"shared_grid_net_pnl_usdt={grid_net}")
    print(f"monthly_report={report}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
