#!/usr/bin/env python3
"""Reprice frozen G26/G28 trade ledgers under deterministic cost scenarios."""
from __future__ import annotations
import argparse
import csv
import math
from pathlib import Path

GROUPS = {
    "G26": "G26_breakout_both_trail_2R_lock_1R_trades.csv",
    "G28": "G28_g26_recursive_state_overlay_trades.csv",
}

def load_rows(path: Path):
    with path.open("r", newline="", encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))
    if not rows:
        raise ValueError(f"empty trade ledger: {path}")
    required = {"position_id", "exit_time_ms", "gross_pnl_usdt", "fees_usdt",
                "funding_usdt", "net_pnl_usdt", "total_slippage_usdt"}
    missing = required.difference(rows[0])
    if missing:
        raise ValueError(f"{path}: missing columns: {sorted(missing)}")
    return sorted(rows, key=lambda r: (int(r["exit_time_ms"]), int(r["position_id"])))

def calculate(rows, scenario):
    equity = peak = 10000.0
    max_dd = gross_profit = gross_loss = fees_total = slip_total = funding_total = gross_total = 0.0
    wins = 0
    for row in rows:
        gross = float(row["gross_pnl_usdt"])
        fees = float(row["fees_usdt"])
        funding = float(row["funding_usdt"])
        slip = float(row["total_slippage_usdt"])
        reconstructed = gross - fees + funding
        recorded = float(row["net_pnl_usdt"])
        if not math.isclose(reconstructed, recorded, rel_tol=1e-8, abs_tol=1e-7):
            raise ValueError(f"base cost reconciliation failed at position {row['position_id']}")
        if scenario == "base":
            multiplier, stressed_funding = 1.0, funding
        elif scenario == "stress_x3":
            multiplier, stressed_funding = 3.0, funding
        elif scenario == "extreme_x5_funding_adverse_x2":
            multiplier, stressed_funding = 5.0, 2.0 * min(funding, 0.0)
        else:
            raise ValueError(scenario)
        net = recorded - (multiplier - 1.0) * slip + (stressed_funding - funding)
        equity += net
        peak = max(peak, equity)
        if peak > 0:
            max_dd = max(max_dd, (peak - equity) / peak)
        if net > 0:
            wins += 1
            gross_profit += net
        elif net < 0:
            gross_loss += -net
        gross_total += gross
        fees_total += fees
        slip_total += multiplier * slip
        funding_total += stressed_funding
    return {
        "trades": len(rows), "end_equity": equity,
        "return_pct": (equity / 10000.0 - 1.0) * 100.0,
        "profit_factor": gross_profit / gross_loss if gross_loss else math.inf,
        "win_rate_pct": wins / len(rows) * 100.0,
        "closed_trade_dd_pct": max_dd * 100.0,
        "gross": gross_total, "fees": fees_total,
        "slippage": slip_total, "funding": funding_total,
    }

def fmt(x):
    return "inf" if math.isinf(x) else f"{x:,.4f}"

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--input-dir", type=Path, default=Path("reports"))
    ap.add_argument("--output", type=Path, default=Path("reports/cost_stress_G26_G28.md"))
    args = ap.parse_args()
    scenarios = ("base", "stress_x3", "extreme_x5_funding_adverse_x2")
    results = {}
    for group, filename in GROUPS.items():
        rows = load_rows(args.input_dir / filename)
        results[group] = {s: calculate(rows, s) for s in scenarios}
    lines = [
        "# T1 — G26/G28 transaction-cost stress replay", "",
        "## Scenario definitions", "",
        "- Base: recorded fees, recorded slippage and recorded historical funding.",
        "- Stress: slippage multiplied by 3; fee rate and historical funding unchanged.",
        "- Extreme: slippage multiplied by 5; positive funding income removed and negative funding payments doubled; fees unchanged.",
        "",
        "Every trade is checked against gross PnL minus fees plus funding = recorded net PnL. Slippage is already embedded in execution prices and is reported separately for attribution.",
        "",
        "## Results", "",
        "| Group | Scenario | End equity (USDT) | Return | PF | Win rate | Trades | Fees | Slippage | Funding | Closed-trade DD proxy |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    labels = {"base": "Base", "stress_x3": "Slippage x3",
              "extreme_x5_funding_adverse_x2": "Slippage x5 + adverse funding x2"}
    for group in ("G26", "G28"):
        for scenario in scenarios:
            r = results[group][scenario]
            lines.append(
                f"| {group} | {labels[scenario]} | {fmt(r['end_equity'])} | "
                f"{r['return_pct']:.4f}% | {fmt(r['profit_factor'])} | "
                f"{r['win_rate_pct']:.4f}% | {r['trades']} | {fmt(r['fees'])} | "
                f"{fmt(r['slippage'])} | {fmt(r['funding'])} | {r['closed_trade_dd_pct']:.4f}% |"
            )
    lines += [
        "", "## Interpretation", "",
        "- PF below 1.0 means net winners do not cover net losers under that scenario.",
        "- Stress and Extreme are ledger repricing sensitivities, not full counterfactual engine backtests. Original quantities, entry/exit times and fills are preserved; changed costs do not feed back into sizing, margin, liquidation, order acceptance or later strategy decisions.",
        "- Closed-trade DD proxy is calculated only at trade exits. It omits intratrade mark-to-market excursions and is not the engine-reported maximum drawdown.",
        "- Base/Stress use historical funding. Extreme is a conservative deterministic penalty, not a forecast.",
        "- If Stress PF is below 0.95, classify the group as cost-sensitive; subsequent strategy experiments should be evaluated under at least Stress.",
        "",
        "## Reproduction", "",
        "    python3 scripts/analyze_cost_stress.py --input-dir reports --output reports/cost_stress_G26_G28.md",
        "",
    ]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text("\n".join(lines), encoding="utf-8")
    print(f"Wrote {args.output}")

if __name__ == "__main__":
    main()
