#!/usr/bin/env python3
"""Causal entry-regime and post-entry path diagnostics for BTCUSDT trend trades.

Regime labels use only completed 4h candles before each entry. Forward path
statistics use 1m candles strictly after entry. This is research diagnostics,
not a strategy or an execution simulation.
"""
import csv, glob, os, sys
from collections import defaultdict

ROOT = "data/historical/binance_um/BTCUSDT"
TRADES = ["G9_matrix_breakout_only_trades.csv", "G11_long_pullback_short_breakout_trades.csv", "G12_long_breakout_short_pullback_trades.csv", "G18_long_breakout_retest_short_breakout_trades.csv", "G26_breakout_both_trail_2R_lock_1R_trades.csv", "G28_sparrow_long_original_short_original_grid_trades.csv", "G29_strategy001_full_rules_original_short_original_grid_trades.csv", "G34_strategy001_reject_4h_range_entries_trades.csv", "G35_g9_breakout_short_only_original_grid_trades.csv", "G36_strategy001_reject_4h_range_and_up_impulse_trades.csv", "G37_g35_short_only_cost_stress_1p5x_trades.csv"]
OUT = "reports/entry_regime_diagnostics.csv"
SUMMARY = "reports/entry_regime_summary.csv"

def load_ohlc(path, skip=2):
    rows=[]
    with open(path, newline="") as f:
        for _ in range(skip): next(f)
        for r in csv.reader(f):
            if len(r) >= 6:
                rows.append((int(r[0]), float(r[2]), float(r[3]), float(r[4]), float(r[5])))
    return rows

def percentile(values, p):
    if not values: return 0.0
    a=sorted(values); return a[min(len(a)-1, int((len(a)-1)*p))]

one = load_ohlc(os.path.join(ROOT, "BTCUSDT_1m.csv"))
four = load_ohlc(os.path.join(ROOT, "BTCUSDT_4h.csv"))
ots=[r[0] for r in one]; fts=[r[0] for r in four]
# 4h rolling completed-bar features, indexed by candle position.
features=[]
for i, bar in enumerate(four):
    if i < 18:
        features.append(None); continue
    start24=i-5; start72=i-17
    c=bar[4]; c24=four[i-6][4]; c72=four[i-18][4]
    ret24=c/c24-1.0; ret72=c/c72-1.0
    window=four[i-5:i+1]
    hi=max(x[2] for x in window); lo=min(x[3] for x in window)
    changes=[abs(four[j][4]/four[j-1][4]-1.0) for j in range(i-5,i+1)]
    path=sum(changes)
    efficiency=abs(ret24)/(path if path else 1e-12)
    range24=(hi-lo)/c
    # Last completed 4h candle range relative to preceding 20 completed candles.
    prior=[(four[j][2]-four[j][3])/four[j][1] for j in range(i-20,i)] if i>=20 else []
    last_range=(bar[2]-bar[3])/bar[1]
    med_range=percentile(prior,0.5) if prior else 0.0
    expansion=last_range/(med_range if med_range else 1e-12)
    if ret24 >= 0.02 and efficiency >= 0.42:
        regime="up_impulse"
    elif ret24 <= -0.02 and efficiency >= 0.42:
        regime="down_impulse"
    elif abs(ret24) <= 0.0075 and efficiency <= 0.32:
        regime="range"
    else:
        regime="transition"
    features.append((regime,ret24,ret72,range24,efficiency,expansion))

os.makedirs("reports",exist_ok=True)
details=[]
for filename in TRADES:
    path=os.path.join(ROOT,filename)
    if not os.path.exists(path):
        print("missing",path); continue
    with open(path,newline="") as f:
        for t in csv.DictReader(f):
            if t.get("sleeve") != "trend": continue
            entry=int(t["entry_time_ms"]); side=t["side"]
            # Only candles whose close is strictly before entry can define regime.
            fi=__import__("bisect").bisect_right(fts,entry-4*3600000)-1
            if fi<18 or features[fi] is None: continue
            regime,ret24,ret72,range24,eff,exp=features[fi]
            oi=__import__("bisect").bisect_right(ots,entry)
            if oi>=len(one): continue
            ep=float(t["entry_price"]); stop=float(t["initial_stop_price"])
            risk=abs(ep-stop)
            if risk<=0: continue
            forward={}
            for hours in (6,24):
                end=__import__("bisect").bisect_right(ots,entry+hours*3600000)
                chunk=one[oi:end]
                if not chunk: continue
                high=max(x[2] for x in chunk); low=min(x[3] for x in chunk); close=chunk[-1][4]
                if side=="long":
                    mfe=(high-ep)/risk; mae=(ep-low)/risk; signed=(close/ep-1)*100
                else:
                    mfe=(ep-low)/risk; mae=(high-ep)/risk; signed=(ep/close-1)*100
                forward[hours]=(mfe,mae,signed)
            if 6 not in forward or 24 not in forward: continue
            aligned=("long"==side and regime=="up_impulse") or ("short"==side and regime=="down_impulse")
            adverse=("long"==side and regime=="down_impulse") or ("short"==side and regime=="up_impulse")
            details.append({
                "group":t["group"],"position_id":t["position_id"],"side":side,
                "entry_time_ms":entry,"entry_regime":regime,"aligned_impulse":int(aligned),
                "counter_impulse":int(adverse),"ret24h_before_pct":ret24*100,
                "ret72h_before_pct":ret72*100,"range24h_pct":range24*100,
                "path_efficiency24h":eff,"last4h_range_expansion":exp,
                "mfe6h_r":forward[6][0],"mae6h_r":forward[6][1],"signed_return6h_pct":forward[6][2],
                "mfe24h_r":forward[24][0],"mae24h_r":forward[24][1],"signed_return24h_pct":forward[24][2],
                "trade_net_pnl_usdt":float(t["net_pnl_usdt"]),"exit_reason":t["exit_reason"]
            })

fields=list(details[0]) if details else []
with open(OUT,"w",newline="") as f:
    w=csv.DictWriter(f,fieldnames=fields); w.writeheader(); w.writerows(details)

keys=defaultdict(list)
for d in details:
    keys[(d["group"],d["side"],d["entry_regime"])].append(d)
summary=[]
for (group,side,regime),items in sorted(keys.items()):
    n=len(items); net=sum(x["trade_net_pnl_usdt"] for x in items)
    summary.append({
        "group":group,"side":side,"entry_regime":regime,"trades":n,
        "net_pnl_usdt":round(net,6),"avg_net_pnl_usdt":round(net/n,6),
        "win_rate_pct":round(100*sum(x["trade_net_pnl_usdt"]>0 for x in items)/n,3),
        "avg_mfe6h_r":round(sum(x["mfe6h_r"] for x in items)/n,4),
        "avg_mae6h_r":round(sum(x["mae6h_r"] for x in items)/n,4),
        "avg_signed_return6h_pct":round(sum(x["signed_return6h_pct"] for x in items)/n,4),
        "avg_mfe24h_r":round(sum(x["mfe24h_r"] for x in items)/n,4),
        "avg_mae24h_r":round(sum(x["mae24h_r"] for x in items)/n,4),
        "avg_signed_return24h_pct":round(sum(x["signed_return24h_pct"] for x in items)/n,4),
        "aligned_impulse_trades":sum(x["aligned_impulse"] for x in items),
        "counter_impulse_trades":sum(x["counter_impulse"] for x in items)
    })
with open(SUMMARY,"w",newline="") as f:
    w=csv.DictWriter(f,fieldnames=list(summary[0]) if summary else []); w.writeheader(); w.writerows(summary)
print(f"entry regime diagnostics: {len(details)} trend trades; wrote {OUT} and {SUMMARY}")

# [run-matrix-backtest] compare G9/G26 with directional entry variants.
