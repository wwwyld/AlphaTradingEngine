# Multi-timeframe BTCUSDT market data

The multi-timeframe adapter uses only public Binance USD-M Futures market-data endpoints. It requests the premium-index mark price plus 100 klines each for 15m, 1h and 4h. The newest still-open candle is discarded; the strategy receives closed candles only.

Run in SHADOW mode:

    ./build/binance_trader --market-source=binance-mtf --run-mode=shadow

This adapter has no API credentials and no order-writing capability. It fails closed on malformed responses, invalid candles, insufficient closed history or stale mark-price timestamps. It is a data/strategy validation path, not yet an approved PAPER execution setup. Fees, slippage, account reconciliation and restart/soak acceptance remain separate gates.
