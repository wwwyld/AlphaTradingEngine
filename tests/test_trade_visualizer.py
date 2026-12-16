import csv
import importlib.util
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "generate_trade_visualizer.py"
SPEC = importlib.util.spec_from_file_location("trade_visualizer", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

class TradeVisualizerTests(unittest.TestCase):
    def test_reads_alpha_15m_format(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "candles.csv"
            path.write_text(
                "ALPHA_KLINES_V1\nBTCUSDT,15m\n"
                "1700000000000,1700000899999,10,12,9,11,100\n"
                "1700000900000,1700001799999,11,13,10,12,120\n",
                encoding="utf-8",
            )
            interval, rows = MODULE.read_candles(path)
            self.assertEqual(interval, "15m")
            self.assertEqual(len(rows), 2)
            self.assertEqual(rows[0]["time"], 1700000000)
            self.assertEqual(rows[1]["close"], 12.0)

    def test_reads_trade_ledger_and_keeps_accounting_values(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "trades.csv"
            with path.open("w", newline="", encoding="utf-8") as f:
                writer = csv.DictWriter(f, fieldnames=[
                    "group","position_id","sleeve","side","entry_time_ms","exit_time_ms",
                    "entry_price","exit_price","net_pnl_usdt","exit_reason","initial_stop_price"
                ])
                writer.writeheader()
                writer.writerow({
                    "group":"G1","position_id":"7","sleeve":"trend","side":"long",
                    "entry_time_ms":"1700000000000","exit_time_ms":"1700000900000",
                    "entry_price":"10","exit_price":"11","net_pnl_usdt":"0.95",
                    "exit_reason":"take_profit","initial_stop_price":"9"
                })
            trades = MODULE.read_trades([path])
            self.assertEqual(len(trades), 1)
            self.assertEqual(trades[0]["position_id"], "7")
            self.assertEqual(trades[0]["net_pnl_usdt"], 0.95)
            self.assertEqual(trades[0]["initial_stop_price"], 9.0)

    def test_html_embeds_markers_data_and_trade_ledger(self):
        html = MODULE.HTML.replace("__CANDLESETS__", '{"15m":[{"time":1}],"1h":[{"time":1}]}').replace("__TRADES__", '[{"position_id":"1"}]')
        self.assertIn("series.setMarkers", html)
        self.assertIn("position_id", html)
        self.assertIn("LightweightCharts.createChart", html)
        self.assertIn("handleScroll", html)
        self.assertIn("handleScale", html)
        self.assertIn("timeframes", html)

if __name__ == "__main__":
    unittest.main()
