#!/usr/bin/env python3
"""Causal entry-regime forensics for G26 trend trades.

Uses only fully closed 1h/4h candles before each entry timestamp. The labels are
diagnostic buckets, not strategy signals or claims of causal attribution.
"""
import csv, math, os, statistics
from bisect import bisect_left
from collections import defaultdict

ROOT = "data/historical/binance_um/BTCUSDT"
TRADES = os.path.join(ROOT, "G26_breakout_both_trail_2R_lock_1R_trades.csv")
OUT_TRADES = "reports/G26_entry_regime_trades.csv"
OUT_SUMMARY = "reports/G26_entry_regime_summary.csv"

def load_klines(path):
    rows = []
    with open(path, newline="") as f:
        # Native cache has two metadata lines before the CSV header.
        next(f); next(f)
        for r in csv.reader(f):
            if len(r) < 6: continue
            rows.append((int(r[0]), int(r[1]), float(r[2]), float(r[3]),
                         float(r[4]), float(r[5])))
    return rows

def ema(values, period):
    a = 2.0 / (period + 1.0)
    out = [values[0]]
    for x in values[1:]:
        out.append(a*x + (1.0-a)*out[-1])
    return out

def features(rows, close_times, ts):
    # Strictly use bars whose close timestamp precedes the entry bar open.
    i = bisect_left(close_times, ts) - 1
    if i < 205: return None
    closes = [x[5] for x in rows[:i+1]]
    e20, e50, e200 = ema(closes,20), ema(closes,50), ema(closes,200)
    def er(n):
        if i < n: return 0.0
        path = sum(abs(closes[j]-closes[j-1]) for j in range(i-n+1,i+1))
        return abs(closes[i]-closes[i-n]) / path if path else 0.0
    def ret(n):
        return closes[i]/closes[i-n]-1.0 if i >= n and closes[i-n] else 0.0
    h1 = rows[i][3]; l1 = rows[i][4]
    start = max(0, i-19)
    hi20 = max(x[3] for x in rows[start:i+1])
    lo20 = min(x[4] for x in rows[start:i+1])
    pos20 = (closes[i]-lo20)/(hi20-lo20) if hi20>lo20 else 0.5
    return {
        "close":closes[i], "ema20_50_pct":(e20[i]/e50[i]-1.0)*100.0,
        "ema50_slope10_pct":(e50[i]/e50[max(0,i-10)]-1.0)*100.0,
        "ema200_slope10_pct":(e200[i]/e200[max(0,i-10)]-1.0)*100.0,
        "ret4_pct":ret(4)*100.0, "ret20_pct":ret(20)*100.0,
        "er20":er(20), "range_pos20":pos20,
        "above_ema50":closes[i]>=e50[i], "index":i
    }

def classify(h1,h4):
    if h1 is None or h4 is None: return "warmup_unknown"
    # Fast directional impulse (waterfall / squeeze) requires both return and
    # path-efficiency confirmation; no future bars are consulted.
    if h1["ret4_pct"] <= -1.5 and h1["er20"] >= .35 and not h1["above_ema50"]:
        return "waterfall_down"
    if h1["ret4_pct"] >= 1.5 and h1["er20"] >= .35 and h1["above_ema50"]:
        return "upward_impulse"
    # A range followed by a one-sided short-term extension is separated from trend.
    is_range = abs(h4["ema20_50_pct"]) < .30 and h4["er20"] < .28
    if is_range and h1["ret4_pct"] >= .5 and h1["range_pos20"] >= .80:
        return "range_up_stretch"
    if is_range and h1["ret4_pct"] <= -.5 and h1["range_pos20"] <= .20:
        return "range_down_flush"
    if is_range:
        return "range"
    if (h4["ema20_50_pct"] > .20 and h4["ema200_slope10_pct"] > .03
            and h4["er20"] >= .25):
        return "uptrend"
    if (h4["ema20_50_pct"] < -.20 and h4["ema200_slope10_pct"] < -.03
            and h4["er20"] >= .25):
        return "downtrend"
    return "transition_mixed"

def main():
    os.makedirs("reports",exist_ok=True)
    h1=load_klines(os.path.join(ROOT,"BTCUSDT_1h.csv"))
    h4=load_klines(os.path.join(ROOT,"BTCUSDT_4h.csv"))
    t1=[x[1] for x in h1]; t4=[x[1] for x in h4]
    with open(TRADES,newline="") as f: trades=list(csv.DictReader(f))
    enriched=[]
    for t in trades:
        if t["sleeve"] != "trend": continue
        ts=int(t["entry_time_ms"])
        f1=features(h1,t1,ts); f4=features(h4,t4,ts)
        label=classify(f1,f4)
        row=dict(t); row["entry_regime"]=label
        for prefix,fs in (("h1",f1),("h4",f4)):
            for k in ("ema20_50_pct","ema50_slope10_pct","ema200_slope10_pct",
                      "ret4_pct","ret20_pct","er20","range_pos20"):
                row[prefix+"_"+k]="" if fs is None else fs[k]
        enriched.append(row)
    if not enriched: raise SystemExit("No trend trades found")
    with open(OUT_TRADES,"w",newline="") as f:
        w=csv.DictWriter(f,fieldnames=list(enriched[0].keys()));w.writeheader();w.writerows(enriched)
    groups=defaultdict(list)
    for r in enriched: groups[(r["side"],r["entry_regime"])].append(r)
    fields=["side","entry_regime","trades","wins","win_rate_pct","net_pnl_usdt",
            "gross_pnl_usdt","fees_usdt","funding_usdt","profit_factor",
            "mfe_r_median","mae_r_median","mfe_below_1r","mfe_at_least_2r"]
    with open(OUT_SUMMARY,"w",newline="") as f:
        w=csv.DictWriter(f,fieldnames=fields);w.writeheader()
        for (side,label),rs in sorted(groups.items()):
            net=[float(x["net_pnl_usdt"]) for x in rs]
            win=sum(x>0 for x in net); gp=sum(max(0,x) for x in net); gl=-sum(min(0,x) for x in net)
            w.writerow({"side":side,"entry_regime":label,"trades":len(rs),"wins":win,
                "win_rate_pct":100*win/len(rs),"net_pnl_usdt":sum(net),
                "gross_pnl_usdt":sum(float(x["gross_pnl_usdt"]) for x in rs),
                "fees_usdt":sum(float(x["fees_usdt"]) for x in rs),
                "funding_usdt":sum(float(x["funding_usdt"]) for x in rs),
                "profit_factor":gp/gl if gl else "inf",
                "mfe_r_median":statistics.median(float(x["mfe_r"]) for x in rs),
                "mae_r_median":statistics.median(float(x["mae_r"]) for x in rs),
                "mfe_below_1r":sum(float(x["mfe_r"])<1 for x in rs),
                "mfe_at_least_2r":sum(float(x["mfe_r"])>=2 for x in rs)})
    print("entry_regime_trade_rows="+str(len(enriched)))
    print("entry_regime_summary="+OUT_SUMMARY)
    print("entry_regime_ledger="+OUT_TRADES)
    print("causality=only fully closed H1/H4 bars before entry timestamp")
    print("labels=diagnostic thresholds; inspect raw features before strategy changes; [run-matrix-backtest]")

if __name__=="__main__": main()
