# Trade ledger audit and monthly attribution

## Purpose

This utility makes the G8-G12 trade-ledger review repeatable and prevents shared
grid fills from being counted five times in a strategy comparison.

It is a reporting and data-integrity tool. It does not change C++ strategy
logic, execution assumptions, parameters, or historical results.

## Run

After extracting the G8-G12 trade CSV files into one directory:

```bash
python3 scripts/audit_monthly_trade_ledgers.py \
  --trades-dir /path/to/trades \
  --output-dir reports/monthly-audit
```

The command writes `monthly_trade_attribution.csv`, grouped by scope, UTC exit
month, sleeve, and side. Trend trades retain their G8-G12 group names. The
identical dynamic-grid ledger appears once under scope `SHARED_GRID`. It
reports trade count, gross PnL, fees, funding, net PnL, and recorded slippage.

## Hard validation rules

- All five G8-G12 trade files must exist and contain the required columns.
- Exit time must not precede entry time.
- Monetary fields must be finite decimals.
- Each row must reconcile as `net = gross - fees + funding` within 0.00001 USDT.
- The economic fingerprint of every `dynamic_grid` row must match exactly
  across G8-G12. Group-local position/order IDs are intentionally excluded.
- The shared grid ledger is emitted exactly once in the monthly report.

If a future experiment changes grid behavior for one group, the equality check
fails loudly. That is intentional: the experiment must explicitly declare and
report a non-shared grid sleeve rather than silently mixing incomparable ledgers.

## Verified against the three-year G8-G12 artifact

The existing artifact has 619 `dynamic_grid` rows in each group. After excluding
group-local IDs, all economic rows match exactly across all five groups.

Shared grid totals from one ledger:

- Gross PnL: 19.5896585814 USDT
- Fees: 54.1703672778 USDT
- Funding: -0.1557546573 USDT
- Net PnL: -34.7364633537 USDT
- Recorded entry + exit slippage: 21.6681485614 USDT

This is a proven property of that artifact, not a guarantee that future
experiments will share identical grid fills.

## Interpretation cautions

Recorded slippage is already reflected in the exported gross PnL under the
current ledger convention. Do not subtract it a second time when reconciling
net PnL. The monthly report groups trades by UTC exit month; it is not an
equity-curve or mark-to-market monthly return report.
