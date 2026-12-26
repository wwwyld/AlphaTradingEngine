#!/usr/bin/env python3
"""Summarize full-engine G26/G28 replays under changed execution slippage."""
from pathlib import Path
import re

ROOT = Path("reports")
GROUPS = {
    "G26": "G26_breakout_both_trail_2R_lock_1R",
    "G28": "G28_g26_recursive_state_overlay",
}
SCENARIOS = [
    ("Base (2 bps)", ROOT / "btcusdt-matrix-offline-backtest.txt"),
    ("Stress (6 bps)", ROOT / "engine_stress_x3" / "run.txt"),
    ("Extreme (10 bps)", ROOT / "engine_stress_x5" / "run.txt"),
]
FIELDS = {
    "final_equity": "final_equity_usdt",
    "return_pct": "net_return_pct",
    "max_drawdown_pct": "max_drawdown_pct",
    "trades": "trades",
    "win_rate_pct": "win_rate_pct",
    "profit_factor": "profit_factor",
    "fees": "fees_usdt",
    "slippage": "slippage_usdt",
    "funding": "funding_usdt",
}

def parse(path: Path, prefix: str):
    text = path.read_text(encoding="utf-8")
    result = {}
    for field, suffix in FIELDS.items():
        match = re.search(
            rf"^{re.escape(prefix)}_{re.escape(suffix)}:\\s*([-+0-9.eE]+)\\s*$",
            text, re.MULTILINE,
        )
        if not match:
            raise SystemExit(f"Missing {prefix}_{suffix} in {path}")
        result[field] = float(match.group(1))
    return result

def main():
    data = {}
    for scenario, path in SCENARIOS:
        if not path.is_file():
            raise SystemExit(f"Missing full-engine run log: {path}")
        for group, prefix in GROUPS.items():
            data[(group, scenario)] = parse(path, prefix)

    lines = [
        "# Full-engine execution slippage stress — G26/G28", "",
        "Unlike fixed-ledger repricing, each stress scenario reruns the strategy and execution engine from the same historical data. Changed slippage can alter fill prices, risk-approved quantity, rejected entries, trade count, and subsequent portfolio state.", "",
        "Fees remain at 5 bps taker and historical funding inputs are unchanged. This isolates slippage; it is not the adverse-funding extreme scenario.", "",
        "| Group | Scenario | End equity (USDT) | Return | Max DD | PF | Win rate | Trades | Fees | Slippage | Funding |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for group in GROUPS:
        for scenario, _ in SCENARIOS:
            r = data[(group, scenario)]
            lines.append(
                f"| {group} | {scenario} | {r['final_equity']:,.4f} | "
                f"{r['return_pct']:.4f}% | {r['max_drawdown_pct']:.4f}% | "
                f"{r['profit_factor']:.4f} | {r['win_rate_pct']:.4f}% | "
                f"{int(r['trades'])} | {r['fees']:,.4f} | "
                f"{r['slippage']:,.4f} | {r['funding']:,.4f} |"
            )
    lines += [
        "", "## Interpretation and limitations", "",
        "- This is a full engine replay, so changed execution costs feed back into risk sizing and subsequent strategy state.",
        "- The 6 bps and 10 bps settings correspond to 3x and 5x the frozen 2 bps baseline.",
        "- Historical funding rates and the current minute-resolution mark-price proxy are unchanged across these runs.",
        "- Compare trade counts as well as PF and equity: higher slippage can change which orders pass the shared risk budget.",
        "- These scenarios isolate slippage. Fee-rate and funding-model stresses remain separate experiments.",
        "",
    ]
    (ROOT / "full_engine_cost_stress_G26_G28.md").write_text("\\n".join(lines), encoding="utf-8")

if __name__ == "__main__":
    main()
