# Public Binance mark-price observation

The binance-rest market source polls the public Binance USD-M Futures premium-index endpoint for BTCUSDT. It uses no API key and has no order-writing capability.

Run only in SHADOW mode:

    ./build/binance_trader --market-source=binance-rest --run-mode=shadow

The source polls once per second, reads mark price, last funding rate, and exchange timestamp, and stops on malformed, missing, mismatched, stale (more than 10 seconds old), or implausibly future-dated data. A failed request is fail-closed: the engine exits the market-data loop and emits a source-read failure event. HTTP requests are bounded by a 5-second timeout.

This is a market-data connectivity milestone, not the completed paper-trading runtime. The current default strategy is still FundingRateStrategy; the BTCUSDT 15m/1h/4h trend-pullback-breakout strategy, stop-distance-based 1% equity risk sizing, 1x equity cap, paper fees/slippage, and continuous restart/soak tests must be integrated before PAPER mode can consume live market data.
