#!/usr/bin/env python3
"""Round 63: exploratory co-movement and disagreement audit for Binance Metrics L/S ratios.

All archive-to-endpoint mappings and historical availability remain unverified.
This script deliberately treats the three archive columns as candidate fields only.
"""
import csv, io, json, math, hashlib, urllib.request, zipfile
from datetime import datetime, timezone
from pathlib import Path
from collections import Counter

ROOT=Path("/tmp/round63"); ROOT.mkdir(parents=True, exist_ok=True)
DAYS=["2026-06-24","2026-11-15","2026-12-22"]
FIELDS=["count_long_short_ratio","count_toptrader_long_short_ratio","sum_toptrader_long_short_ratio"]
BASE="https://data.binance.vision/data/futures/um/daily"
def get(url):
    req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-research/round63"})
    with urllib.request.urlopen(req,timeout=30) as r: return r.read()
def download_checked(url,path):
    data=get(url); chk=get(url+".CHECKSUM").decode().strip().split()[0]
    actual=hashlib.sha256(data).hexdigest()
    if actual.lower()!=chk.lower(): raise RuntimeError("SHA256 mismatch: "+url)
    Path(path).write_bytes(data)
    return {"url":url,"bytes":len(data),"sha256":actual,"publisher_sha256":chk,"verified":True}
def parse_ts(s):
    try:
        if str(s).isdigit(): return int(s)
        d=datetime.fromisoformat(str(s).replace("Z","+00:00"))
        if d.tzinfo is None: d=d.replace(tzinfo=timezone.utc)
        return int(d.timestamp()*1000)
    except Exception: return None
def pearson(a,b):
    n=len(a)
    if n<3:return None
    ma=sum(a)/n; mb=sum(b)/n
    va=sum((x-ma)**2 for x in a); vb=sum((y-mb)**2 for y in b)
    return sum((x-ma)*(y-mb) for x,y in zip(a,b))/math.sqrt(va*vb) if va and vb else None
def main():
    out={"round":63,"scope":"exploratory candidate-field disagreement; not endpoint certification","days":{},"limitations":[
      "Metrics field-to-REST mappings are candidate mappings, not certified.",
      "Metrics create_time semantics can vary by archive object version; price alignment is offset sensitivity only.",
      "Top-trader fields require authenticated endpoints for direct validation; no credentials are used.",
      "No causal or trading-edge inference."
    ]}
    all_rows=[]
    for day in DAYS:
        mname=f"BTCUSDT-metrics-{day}.zip"; kname=f"BTCUSDT-5m-{day}.zip"
        mpath=ROOT/mname; kpath=ROOT/kname
        metrics_base=f"{BASE}/metrics/BTCUSDT"
        prov={}
        prov["metrics"]=download_checked(f"{metrics_base}/{mname}",mpath)
        prov["klines"]=download_checked(f"{BASE}/klines/BTCUSDT/5m/{kname}",kpath)
        with zipfile.ZipFile(mpath) as z:
            names=[n for n in z.namelist() if n.endswith(".csv")]
            mr=list(csv.DictReader(io.TextIOWrapper(z.open(names[0]),encoding="utf-8-sig")))
        with zipfile.ZipFile(kpath) as z:
            names=[n for n in z.namelist() if n.endswith(".csv")]
            kr=list(csv.reader(io.TextIOWrapper(z.open(names[0]),encoding="utf-8-sig")))
        m=[]
        for r in mr:
            t=parse_ts(r.get("create_time"))
            try: vals=[float(r[f]) for f in FIELDS]
            except Exception: continue
            if t is not None and all(math.isfinite(v) and v>0 for v in vals):
                m.append((t,vals))
        # Binance 5m kline CSV: open time, open, high, low, close, volume...
        k=[]
        for r in kr:
            try:
                t=int(r[0]); c=float(r[4])
                if c>0:k.append((t,c))
            except Exception: continue
        k.sort()
        cmap={t:c for t,c in k}
        # Build 1h trailing return state at each 5m candle open timestamp.
        states={}
        for i,(t,c) in enumerate(k):
            if i>=12:
                prev=k[i-12][1]
                ret=c/prev-1
                state="up" if ret>0.005 else ("down" if ret< -0.005 else "range")
                states[t]=(ret,state)
        valid=[x for x in m]
        logs=[[math.log(v[j]) for _,v in valid] for j in range(3)]
        pair_corr={}
        for i in range(3):
            for j in range(i+1,3):
                pair_corr[f"{FIELDS[i]}__{FIELDS[j]}"]=pearson(logs[i],logs[j])
        field_summary={}
        for j,f in enumerate(FIELDS):
            vv=[v[j] for _,v in valid]
            field_summary[f]={"min":min(vv),"median":sorted(vv)[len(vv)//2],"max":max(vv),
                              "pct_above_1":100*sum(x>1 for x in vv)/len(vv)}
        delta_logs=[[b-a for a,b in zip(logs[j],logs[j][1:])] for j in range(3)]
        delta_corr={}
        delta_sign={}
        for i in range(3):
            for j in range(i+1,3):
                key=f"{FIELDS[i]}__{FIELDS[j]}"
                delta_corr[key]=pearson(delta_logs[i],delta_logs[j])
                same=sum((a>0 and b>0) or (a<0 and b<0) for a,b in zip(delta_logs[i],delta_logs[j]))
                opposite=sum((a>0 and b<0) or (a<0 and b>0) for a,b in zip(delta_logs[i],delta_logs[j]))
                delta_sign[key]={"same_direction":same,"opposite_direction":opposite,
                                 "n":len(delta_logs[i])}
        sign_counts=Counter()
        transitions=Counter()
        previous=None
        for t,v in valid:
            signs=tuple("L" if x>1 else ("S" if x<1 else "E") for x in v)
            sign_counts["|".join(signs)]+=1
            if previous is not None and signs!=previous: transitions["pattern_changes"]+=1
            previous=signs
        # Timestamp alignment sensitivity. offset = kline_open_time - metrics_create_time.
        alignment={}
        for off in [-300000,0,300000]:
            matched=[]
            for t,v in valid:
                item=states.get(t+off)
                if item: matched.append((v,item[0],item[1]))
            groups={}
            for _,_,st in matched: groups[st]=groups.get(st,0)+1
            means={}
            for j,f in enumerate(FIELDS):
                means[f]={st:sum(math.log(v[j]) for v,r,st2 in matched if st2==st)/sum(1 for v,r,st2 in matched if st2==st) for st in sorted(groups) if any(st2==st for _,_,st2 in matched)}
            alignment[str(off)]={"matched_rows":len(matched),"state_counts":groups,"mean_log_ratio_by_state":means}
        dayout={"provenance":prov,"metrics_rows":len(mr),"klines_rows":len(kr),"valid_joint_rows":len(valid),
          "timestamp_unique":len(set(t for t,_ in valid)),"pairwise_log_ratio_pearson":pair_corr,"field_level_summary":field_summary,
          "first_difference_log_ratio_pearson":delta_corr,"first_difference_sign_agreement":delta_sign,
          "direction_pattern_counts":dict(sign_counts),"direction_pattern_change_count":transitions["pattern_changes"],
          "price_state_alignment_sensitivity":alignment}
        out["days"][day]=dayout
        for t,v in valid:
            all_rows.append({"day":day,"create_time_ms":t,**{FIELDS[j]:v[j] for j in range(3)}})
    with (ROOT/"round63_joint_metrics.csv").open("w",newline="") as f:
        w=csv.DictWriter(f,fieldnames=["day","create_time_ms"]+FIELDS);w.writeheader();w.writerows(all_rows)
    (ROOT/"round63-results.json").write_text(json.dumps(out,indent=2))
    print(json.dumps(out,indent=2))
if __name__=="__main__":main()
