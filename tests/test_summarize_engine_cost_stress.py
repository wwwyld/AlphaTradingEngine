#!/usr/bin/env python3
import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory

MODULE = Path(__file__).resolve().parents[1] / "scripts" / "summarize_engine_cost_stress.py"
spec = importlib.util.spec_from_file_location("summarize_engine_cost_stress", MODULE)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

def main():
    prefix = "G26_breakout_both_trail_2R_lock_1R"
    values = {
        "final_equity_usdt": "9000.5",
        "net_return_pct": "-9.995",
        "max_drawdown_pct": "20.1",
        "trades": "1143",
        "win_rate_pct": "30.2",
        "profit_factor": "0.95",
        "fees_usdt": "3900",
        "slippage_usdt": "1500",
        "funding_usdt": "-45",
    }
    with TemporaryDirectory() as directory:
        path = Path(directory) / "run.txt"
        path.write_text("\n".join(f"{prefix}_{key}: {value}" for key, value in values.items()), encoding="utf-8")
        result = module.parse(path, prefix)
        assert result["final_equity"] == 9000.5
        assert result["trades"] == 1143
        assert result["profit_factor"] == 0.95
        path.write_text(f"{prefix}_final_equity_usdt: 9000.5\n", encoding="utf-8")
        try:
            module.parse(path, prefix)
        except SystemExit:
            pass
        else:
            raise AssertionError("parser must reject incomplete engine reports")
    print("[PASS] full-engine stress report parser")

if __name__ == "__main__":
    main()
