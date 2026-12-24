#!/usr/bin/env python3
"""Round 66: explore account-position gap against OI, taker flow and price state."""
import csv, io, json, math, hashlib, urllib.request, zipfile
from datetime import datetime, timezone
from pathlib import Path
from statistics import median

ROOT=Path("/tmp/round66"); ROOT.mkdir(parents=True,exist_ok=True)
DAYS=["2024-01-15","2024-01-20","2024-02-07","2024-02-15","2024-03-14","2024-03-15","2024-04-15","2024-04-21","2024-05-15","2024-05-16","2024-06-15","2024-06-23","2024-07-06","2024-07-15","2024-08-15","2024-08-21","2024-09-12","2024-09-15","2024-10-15","2024-10-23","2024-11-15","2024-11-18","2024-12-01","2024-12-15","2025-01-15","2025-01-28","2025-02-15","2025-02-27","2025-03-15","2025-03-26","2025-04-15","2025-04-25","2025-05-15","2025-05-20","2025-06-07","2025-06-15","2025-07-14","2025-07-15","2025-08-15","2025-08-17","2025-09-15","2025-09-28","2025-10-03","2025-10-15","2025-11-10","2025-11-15","2025-12-15","2025-12-21","2026-01-15","2026-01-28","2026-02-15","2026-02-27","2026-03-14","2026-03-15","2026-04-15","2026-04-17","2026-05-08","2026-05-15","2026-06-15","2026-06-23","2026-07-10","2026-07-15","2026-08-05","2026-08-15","2026-09-15","2026-09-16","2026-10-03","2026-10-15","2026-11-14","2026-11-15","2026-12-15","2026-12-17"]
BASE="https://data.binance.vision/data/futures/um/daily"
RATIO_FIELDS=["count_long_short_ratio","count_toptrader_long_short_ratio","sum_toptrader_long_short_ratio"]
AUX_FIELDS=["sum_open_interest","sum_taker_long_short_vol_ratio"]
def get(url):
    req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-research/round66"})
    with urllib.request.urlopen(req,timeout=30) as r:return r.read()
def checked(url,path):
    b=get(url); h=get(url+".CHECKSUM").decode().strip().split()[0]; a=hashlib.sha256(b).hexdigest()
    if a.lower()!=h.lower():raise RuntimeError("publisher checksum mismatch: "+url)
    Path(path).write_bytes(b)
    return {"url":url,"bytes":len(b),"sha256":a,"publisher_sha256":h,"verified":True}
def ts(s):
    try:
        if str(s).isdigit():return int(s)
        d=datetime.fromisoformat(str(s).replace("Z","+00:00"))
        if d.tzinfo is None:d=d.replace(tzinfo=timezone.utc)
        return int(d.timestamp()*1000)
    except:return None
def corr(a,b):
    z=[(x,y) for x,y in zip(a,b) if x is not None and y is not None and math.isfinite(x) and math.isfinite(y)]
    if len(z)<5:return None
    ax=[x for x,y in z]; by=[y for x,y in z]; ma=sum(ax)/len(ax); mb=sum(by)/len(by)
    va=sum((x-ma)**2 for x in ax); vb=sum((y-mb)**2 for y in by)
    return sum((x-ma)*(y-mb) for x,y in z)/math.sqrt(va*vb) if va and vb else None
def main():
    out={"round":66,"scope":"exploratory same-day association; no point-in-time or causal claims","days":{},"limitations":[
      "The three Metrics long/short fields remain candidate mappings, not historically REST-certified.",
      "Metrics create_time observation and earliest-availability semantics remain unverified.",
      "Taker ratio and OI are auxiliary archive fields with their own temporal contracts; offsets are sensitivity checks only.",
      "A positive account-position gap is a relative ratio comparison, not an absolute position-size estimate.",
      "No psychological state or trading edge is directly observed."
    ]}
    for day in DAYS:
        mn=f"BTCUSDT-metrics-{day}.zip"; kn=f"BTCUSDT-5m-{day}.zip"
        mp=ROOT/mn; kp=ROOT/kn
        prov={"metrics":checked(f"{BASE}/metrics/BTCUSDT/{mn}",mp),
              "klines":checked(f"{BASE}/klines/BTCUSDT/5m/{kn}",kp)}
        with zipfile.ZipFile(mp) as z:
            fn=[n for n in z.namelist() if n.endswith(".csv")][0]
            mr=list(csv.DictReader(io.TextIOWrapper(z.open(fn),encoding="utf-8-sig")))
        with zipfile.ZipFile(kp) as z:
            fn=[n for n in z.namelist() if n.endswith(".csv")][0]
            kr=list(csv.reader(io.TextIOWrapper(z.open(fn),encoding="utf-8-sig")))
        rows=[]
        for r in mr:
            t=ts(r.get("create_time"))
            try:
                rv=[float(r[f]) for f in RATIO_FIELDS]
                oi=float(r["sum_open_interest"])
                tak=float(r["sum_taker_long_short_vol_ratio"])
            except:continue
            if t is not None and all(math.isfinite(x) and x>0 for x in rv) and oi>0 and math.isfinite(tak) and tak>0:
                gap=math.log(rv[2])-math.log(rv[1])
                breadth_gap=math.log(rv[1])-math.log(rv[0])
                rows.append({"t":t,"gap":gap,"breadth_gap":breadth_gap,"oi":oi,"taker_log":math.log(tak),"ratios":rv})
        rows.sort(key=lambda x:x["t"])
        k=[]
        for r in kr:
            try:
                t=int(r[0]); c=float(r[4])
                if c>0:k.append((t,c))
            except:continue
        k.sort()
        price={}
        closes=[c for t,c in k]
        for i,(t,c) in enumerate(k):
            if i>=12:
                ret=c/closes[i-12]-1
                rets=[math.log(closes[j]/closes[j-1]) for j in range(i-11,i+1) if closes[j-1]>0]
                rv=math.sqrt(sum(x*x for x in rets))
                st="up" if ret>0.005 else ("down" if ret< -0.005 else "range")
                price[t]={"ret1h":ret,"rv1h":rv,"state":st}
        # Sequential OI change within the Metrics file; not a certified public-availability series.
        oi_changes=[None]
        oi_noncontiguous_intervals=0
        for a,b in zip(rows,rows[1:]):
            if b["t"]-a["t"]==300000 and a["oi"]>0 and b["oi"]>0:
                oi_changes.append(math.log(b["oi"]/a["oi"]))
            else:
                oi_changes.append(None)
                oi_noncontiguous_intervals+=1
        offsets={}
        for off in [-300000,0,300000]:
            aligned=[]
            for i,r in enumerate(rows):
                p=price.get(r["t"]+off)
                if p:
                    aligned.append((r,oi_changes[i],p))
            states={}
            for r,doi,p in aligned:
                s=p["state"]; states.setdefault(s,[]).append((r,doi,p))
            by_state={}
            for s,items in states.items():
                by_state[s]={
                  "n":len(items),
                  "mean_gap":sum(x[0]["gap"] for x in items)/len(items),
                  "mean_breadth_gap":sum(x[0]["breadth_gap"] for x in items)/len(items),
                  "mean_taker_log_ratio":sum(x[0]["taker_log"] for x in items)/len(items),
                  "mean_oi_log_change":sum(x[1] for x in items if x[1] is not None)/max(1,sum(x[1] is not None for x in items)),
                  "mean_abs_1h_return":sum(abs(x[2]["ret1h"]) for x in items)/len(items),
                  "mean_1h_realized_vol":sum(x[2]["rv1h"] for x in items)/len(items)}
            offsets[str(off)]={
              "matched_rows":len(aligned),"state_summary":by_state,
              "daily_corr_gap_vs_oi_change":corr([x[1] for x in aligned],[x[0]["gap"] for x in aligned]),
              "daily_corr_gap_vs_taker_log_ratio":corr([x[0]["gap"] for x in aligned],[x[0]["taker_log"] for x in aligned]),
              "daily_corr_gap_vs_abs_1h_return":corr([x[0]["gap"] for x in aligned],[abs(x[2]["ret1h"]) for x in aligned]),
              "daily_corr_gap_vs_1h_realized_vol":corr([x[0]["gap"] for x in aligned],[x[2]["rv1h"] for x in aligned]),
              "daily_corr_breadth_gap_vs_oi_change":corr([x[0]["breadth_gap"] for x in aligned],[x[1] for x in aligned]),
              "daily_corr_breadth_gap_vs_taker_log_ratio":corr([x[0]["breadth_gap"] for x in aligned],[x[0]["taker_log"] for x in aligned]),
              "daily_corr_breadth_gap_vs_abs_1h_return":corr([x[0]["breadth_gap"] for x in aligned],[abs(x[2]["ret1h"]) for x in aligned]),
              "daily_corr_breadth_gap_vs_1h_realized_vol":corr([x[0]["breadth_gap"] for x in aligned],[x[2]["rv1h"] for x in aligned])}
        out["days"][day]={"provenance":prov,"metrics_rows":len(mr),"valid_ratio_aux_rows":len(rows),
                          "metrics_timestamp_unique":len(set(x["t"] for x in rows)),
                          "oi_change_valid_intervals":sum(x is not None for x in oi_changes),
                          "oi_change_noncontiguous_or_missing_intervals":oi_noncontiguous_intervals,
                          "offset_sensitivity":offsets}
    # Daily correlations are the units of comparison; never pool 5m rows as independent days.
    agg={}
    for off in ["-300000","0","300000"]:
        agg[off]={}
        for field in ["daily_corr_gap_vs_oi_change","daily_corr_gap_vs_taker_log_ratio","daily_corr_gap_vs_abs_1h_return","daily_corr_gap_vs_1h_realized_vol",
                      "daily_corr_breadth_gap_vs_oi_change","daily_corr_breadth_gap_vs_taker_log_ratio","daily_corr_breadth_gap_vs_abs_1h_return","daily_corr_breadth_gap_vs_1h_realized_vol"]:
            vals=[x["offset_sensitivity"][off][field] for x in out["days"].values() if x["offset_sensitivity"][off][field] is not None]
            agg[off][field]={"days":len(vals),"median":median(vals) if vals else None,"min":min(vals) if vals else None,"max":max(vals) if vals else None}
    out["cross_day_daily_correlation_summary"]=agg
    (ROOT/"round66-results.json").write_text(json.dumps(out,indent=2))
    print(json.dumps(out,indent=2))
if __name__=="__main__":main()
