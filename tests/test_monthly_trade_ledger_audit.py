import importlib.util
import unittest
from decimal import Decimal
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "audit_monthly_trade_ledgers.py"
SPEC = importlib.util.spec_from_file_location("trade_ledger_audit", SCRIPT)
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


def row(group, net="0.8", price="100"):
    return {
        "group": group, "position_id": "1", "sleeve": "dynamic_grid",
        "side": "long", "entry_time_ms": "1704067200000",
        "exit_time_ms": "1704070800000", "quantity": "0.1",
        "entry_price": price, "exit_price": "110",
        "gross_pnl_usdt": "1", "fees_usdt": "0.2",
        "funding_usdt": "0", "net_pnl_usdt": net,
        "total_slippage_usdt": "0.01", "exit_reason": "take_profit",
        "_net_pnl_usdt": Decimal(net),
    }


class SharedGridAuditTests(unittest.TestCase):
    def test_identical_shared_grid_is_counted_once(self):
        groups = {name: [row(name)] for name in ("G8", "G9", "G10", "G11", "G12")}
        count, net = AUDIT.audit_shared_grid(groups)
        self.assertEqual(count, 1)
        self.assertEqual(net, Decimal("0.8"))

    def test_changed_grid_economics_fails(self):
        groups = {name: [row(name)] for name in ("G8", "G9", "G10", "G11", "G12")}
        groups["G12"] = [row("G12", price="101")]
        with self.assertRaisesRegex(ValueError, "shared grid ledger differs"):
            AUDIT.audit_shared_grid(groups)


if __name__ == "__main__":
    unittest.main()
