# Sparrow long integration boundary

The first compile exposed a C++17 constructor issue; that is fixed in the header. The shared executor currently only accepts entry orders and closes positions through protective stops, targets, regime handoffs or end-of-data. It has no strategy-specified close-event stream.

The Sparrow rule is an EMA50/EMA100 bearish-cross exit. It must be represented as a timestamped close event and processed at the first 1m open after the completed 5m signal candle. Reusing a stop price as a disguised exit would falsify the strategy. The integration therefore needs:
1. a 5m-to-1m event adapter with strict next-open timestamp mapping;
2. a close-event schedule in the shared execution engine, scoped to the Sparrow long position;
3. a risk-sizing distance separate from an actual protective stop, so the 1% risk budget can size the trade without silently adding a stop exit;
4. an audit trail reason such as `sparrow_ema_exit`;
5. regression tests proving that the event never executes on the signal candle and that short/grid orders and existing baseline execution remain unchanged.

Until these are implemented and the full three-year workflow succeeds, this branch is not a completed strategy swap and no performance result should be reported.
