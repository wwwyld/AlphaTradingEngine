#!/usr/bin/env python3
"""Round 73: pre-transition lead/placebo test for ratio-gap movement."""
import csv,io,json,math,random,zipfile
from pathlib import Path
from statistics import median
import ratio_gap_persistence_horizons72 as r72

def main():
    root=Path("/tmp/round73"); root.mkdir(parents=True,exist_ok=True)
    out={"round":73,"method":"Round 72 event definition and joint pre-event volatility/absolute-return matching; pre-onset lead window placebo","days":{},"summary":{},"limitations":[
      "This is a lead/placebo diagnostic, not a causal identification strategy.",
      "G is a relative account/position ratio composition, not absolute exposure or trader identity.",
      "Metrics field mappings and earliest public availability remain uncertified.",
      "The 72 selected dates are not a continuous three-year census.",
      "Matching and stable-control selection can induce selection bias; unmatched events are excluded."
    ]}
    rng=random.Random(20261225)
    for day in r72.DAYS:
      mn=f"BTCUSDT-metrics-{day}.zip"; kn=f"BTCUSDT-5m-{day}.zip"
      mp=root/mn; kp=root/kn
      prov={"metrics":r72.checked(f"{r72.BASE}/metrics/BTCUSDT/{mn}",mp),
            "klines":r72.checked(f"{r72.BASE}/klines/BTCUSDT/5m/{kn}",kp)}
      mr=r72.load_csv_zip(mp)
      with zipfile.ZipFile(kp) as z:
        n=[x for x in z.namelist() if x.endswith(".csv")][0]
        kr=list(csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
      m={}
      for row in mr:
        t=r72.ts(row.get("create_time"))
        try:
          vals=[float(row[f]) for f in r72.FIELDS]
          if t is not None and all(math.isfinite(v) and v>0 for v in vals):
            m[t]=math.log(vals[2])-0.5*(math.log(vals[0])+math.log(vals[1]))
        except: pass
      k=[]
      for row in kr:
        try:
          t=int(row[0]); c=float(row[4])
          if c>0:k.append((t,c))
        except: pass
      k.sort(); closes=[v for _,v in k]; p={}
      for i,(t,c) in enumerate(k):
        if i<12: continue
        ret=c/closes[i-12]-1
        lr=[math.log(closes[j]/closes[j-1]) for j in range(i-11,i+1) if closes[j-1]>0]
        rv=math.sqrt(sum(v*v for v in lr))
        state="up" if ret>0.005 else ("down" if ret< -0.005 else "range")
        p[t]=(state,ret,rv)
      rows=[]
      for t,g in sorted(m.items()):
        q=p.get(t)
        if q: rows.append({"t":t,"g":g,"state":q[0],"ret":q[1],"rv":q[2]})
      gaps=[x["g"] for x in rows]
      events=[]
      for i in range(6,len(rows)-26):
        old=rows[i-1]["state"]; new=rows[i]["state"]
        if new==old or rows[i+1]["state"]!=new or rows[i+2]["state"]!=new: continue
        if rows[i-2]["state"]!=old or rows[i-3]["state"]!=old: continue
        if events and i-events[-1]["i"]<27: continue
        events.append({"i":i,"old":old,"new":new,"rv":rows[i]["rv"],"ar":abs(rows[i]["ret"])})
      rvmu=sum(x["rv"] for x in rows)/len(rows); armu=sum(abs(x["ret"]) for x in rows)/len(rows)
      rvsd=math.sqrt(sum((x["rv"]-rvmu)**2 for x in rows)/len(rows)) or 1
      arsd=math.sqrt(sum((abs(x["ret"])-armu)**2 for x in rows)/len(rows)) or 1
      cand=[]
      for ei,e in enumerate(events):
        for j in range(6,len(rows)-26):
          if rows[j-1]["state"]!=e["old"]: continue
          if any(rows[q]["state"]!=e["old"] for q in range(j-6,j+27)): continue
          if any(abs(j-v["i"])<27 for v in events): continue
          dist=math.sqrt(((rows[j]["rv"]-e["rv"])/rvsd)**2+((abs(rows[j]["ret"])-e["ar"])/arsd)**2)
          cand.append((dist,ei,j))
      used_e=set(); used_c=[]; pairs=[]
      for dist,ei,j in sorted(cand):
        if ei in used_e or any(abs(j-v)<27 for v in used_c): continue
        used_e.add(ei); used_c.append(j); e=events[ei]
        # Lead window: five-minute bars from 30m to 5m before transition onset.
        a,b=e["i"]-6,e["i"]-1
        ca,cb=j-6,j-1
        pairs.append({"type":e["old"]+"->"+e["new"],"event_i":e["i"],"control_i":j,
          "event_net":abs(gaps[b]-gaps[a]),"control_net":abs(gaps[cb]-gaps[ca]),
          "event_path":sum(abs(gaps[x]-gaps[x-1]) for x in range(a+1,b+1)),
          "control_path":sum(abs(gaps[x]-gaps[x-1]) for x in range(ca+1,cb+1))})
      out["days"][day]={"provenance":prov,"rows":len(rows),"events":len(events),"matched":len(pairs),
        "control_reuse":len(pairs)-len(set(x["control_i"] for x in pairs)),
        "control_overlap_pairs":sum(1 for x in range(len(pairs)) for y in range(x+1,len(pairs)) if abs(pairs[x]["control_i"]-pairs[y]["control_i"])<27),
        "pairs":pairs}
    daily=[]
    for day,d in out["days"].items():
      if not d["pairs"]: continue
      ps=d["pairs"]
      daily.append({"day":day,"matched":len(ps),
        "net":sum(x["event_net"]-x["control_net"] for x in ps)/len(ps),
        "path":sum(x["event_path"]-x["control_path"] for x in ps)/len(ps)})
    def ci(vals):
      if not vals:return None
      samples=[]
      for _ in range(20000):
        s=sorted(vals[rng.randrange(len(vals))] for _ in vals)
        n=len(s); samples.append(s[n//2] if n%2 else (s[n//2-1]+s[n//2])/2)
      samples.sort()
      return [samples[int(.025*len(samples))],samples[int(.975*len(samples))-1]]
    net=[x["net"] for x in daily]; path=[x["path"] for x in daily]
    out["summary"]={"confirmed_events":sum(x["events"] for x in out["days"].values()),
      "matched_events":sum(x["matched"] for x in out["days"].values()),"valid_dates":len(daily),
      "control_reuse":sum(x["control_reuse"] for x in out["days"].values()),
      "control_overlap_pairs":sum(x["control_overlap_pairs"] for x in out["days"].values()),
      "net_daily_median":median(net) if net else None,"net_date_bootstrap_95ci":ci(net),
      "net_positive_dates":sum(x>0 for x in net),"net_negative_dates":sum(x<0 for x in net),
      "path_daily_median":median(path) if path else None,"path_date_bootstrap_95ci":ci(path),
      "path_positive_dates":sum(x>0 for x in path),"path_negative_dates":sum(x<0 for x in path),
      "daily":daily}
    print(json.dumps(out,indent=2))
    (root/"round73-results.json").write_text(json.dumps(out,indent=2))
if __name__=="__main__": main()
