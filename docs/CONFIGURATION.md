# Environment and Configuration

## Environment variables

The application reads these variables from its process environment:

| Variable | Required | Purpose |
|---|---:|---|
| `BINANCE_API_KEY` | Only for authenticated exchange calls | Binance API key |
| `BINANCE_API_SECRET` | Only for signed exchange calls | Binance API secret |

A placeholder template is provided in `.env.example`. The C++ application does not parse `.env` files automatically. Export the variables in the shell or inject them through your deployment environment.

Linux/macOS:

```bash
export BINANCE_API_KEY="your_key"
export BINANCE_API_SECRET="your_secret"
```

PowerShell:

```powershell
$env:BINANCE_API_KEY = "your_key"
$env:BINANCE_API_SECRET = "your_secret"
```

Do not place actual values in shell history, screenshots, issues, source files, or CI variables unless a workflow explicitly requires them. Never commit a populated `.env`.

## Risk configuration

Default configuration: `config/risk.conf`.

The loader recognizes these keys:

| Key | Meaning |
|---|---|
| `max_abs_position_qty` | Maximum absolute position quantity |
| `max_order_notional` | Maximum order notional |
| `max_orders_per_minute` | Order frequency limit |
| `max_consecutive_losses` | Consecutive-loss circuit-breaker threshold |
| `max_daily_loss` | Daily loss circuit-breaker threshold |

Example:

```ini
max_abs_position_qty=0.01
max_order_notional=200.0
max_orders_per_minute=3
max_consecutive_losses=2
max_daily_loss=60.0
```

Profile-specific files may be placed at `config/<profile>/risk.conf`. For example, `--profile=default` checks `config/default/risk.conf` and falls back to `config/risk.conf` according to the current loader behavior.

The current loader starts from defaults when a file is absent and does not yet provide comprehensive strict validation for malformed or out-of-range values. Review configuration manually; do not assume invalid values always fail closed.

## Runtime paths

The application currently uses relative paths for some configuration and runtime state files. Launch from the repository root unless a future configuration change explicitly makes paths configurable.
