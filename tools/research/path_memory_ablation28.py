#!/usr/bin/env python3
"""Round 28: path-memory ablation, non-overlap sensitivity, and monthly stability."""
import argparse
from pathlib import Path
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import log_loss, balanced_accuracy_score

TFS = ["15m", "1h", "4h", "1d"]

def build_samples(price_path, out):
    raw = pd.read_csv(price_path, usecols=["timestamp_ms", "trade_close"])
    raw["ts"] = pd.to_datetime(raw.timestamp_ms, unit="ms", utc=True)
    raw = raw.set_index("ts").sort_index()
    rules = {"15m":"15min","1h":"1h","4h":"4h","1d":"1D"}
    widths = {"15m":pd.Timedelta(minutes=15),"1h":pd.Timedelta(hours=1),
              "4h":pd.Timedelta(hours=4),"1d":pd.Timedelta(days=1)}
    states = {}
    for tf, rule in rules.items():
        bars = raw.trade_close.resample(rule, label="left", closed="left").last().dropna().to_frame("close")
        bars["fast"] = bars.close.ewm(span=20, adjust=False, min_periods=20).mean()
        bars["slow"] = bars.close.ewm(span=50, adjust=False, min_periods=50).mean()
        state = np.where((bars.close > bars.slow) & (bars.fast > bars.slow), "bull",
                 np.where((bars.close < bars.slow) & (bars.fast < bars.slow), "bear", "neutral")).astype(object)
        state[bars[["fast","slow"]].isna().any(axis=1).to_numpy()] = "unknown"
        states[tf] = (bars.index.asi8 + widths[tf].value, state)
    ends, vals = states["4h"]
    rows = []
    for i, t in enumerate(ends):
        target_i = i + 6
        if target_i >= len(vals): continue
        ts = pd.Timestamp(t, tz="UTC")
        row = {"time":ts, "year":ts.year, "target":vals[target_i]}
        for tf, (e,v) in states.items():
            j = np.searchsorted(e, t, side="right") - 1
            row[tf] = v[j] if j >= 0 else "unknown"
            row[tf+"_prev"] = v[j-1] if j >= 1 else "unknown"
        rows.append(row)
    d = pd.DataFrame(rows)
    d = d[~d[TFS].eq("unknown").any(axis=1)]
    d = d[d.target != "unknown"].copy()
    d.to_csv(out/"round28_samples.csv", index=False)
    return d

def fit_eval(train, test, cols):
    tr = ColumnTransformer([("cat", OneHotEncoder(handle_unknown="ignore"), cols)])
    model = make_pipeline(tr, LogisticRegression(C=0.5, max_iter=1500))
    model.fit(train[cols], train.target)
    probs = model.predict_proba(test[cols])
    classes = model.named_steps["logisticregression"].classes_
    return log_loss(test.target, probs, labels=classes), balanced_accuracy_score(test.target, classes[np.argmax(probs,axis=1)])

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--price-bars",required=True)
    ap.add_argument("--out-dir",default="/tmp/round28")
    a=ap.parse_args(); out=Path(a.out_dir); out.mkdir(parents=True,exist_ok=True)
    d=build_samples(a.price_bars,out); d["time"]=pd.to_datetime(d.time,utc=True)
    current=TFS
    models={
      "parent_only":["4h","1d"], "all_current":current,
      "all_plus_15m_prev":current+["15m_prev"],
      "all_plus_1h_prev":current+["1h_prev"],
      "all_plus_4h_prev":current+["4h_prev"],
      "all_plus_1d_prev":current+["1d_prev"],
      "all_plus_15m_1h_prev":current+["15m_prev","1h_prev"],
      "all_plus_4h_1d_prev":current+["4h_prev","1d_prev"],
      "all_path":current+[tf+"_prev" for tf in TFS],
    }
    summaries=[]; monthly=[]
    for year in (2025,2026):
        start=pd.Timestamp(f"{year}-01-01",tz="UTC")
        train=d[d.time+pd.Timedelta(hours=24)<start]
        test=d[(d.time>=start)&(d.time<pd.Timestamp(f"{year+1}-01-01",tz="UTC"))].copy()
        for name,cols in models.items():
            ll,ba=fit_eval(train,test,cols)
            summaries.append({"year":year,"model":name,"n_train":len(train),"n_test":len(test),"logloss":ll,"balanced_accuracy":ba})
            tr=ColumnTransformer([("cat",OneHotEncoder(handle_unknown="ignore"),cols)])
            model=make_pipeline(tr,LogisticRegression(C=0.5,max_iter=1500))
            model.fit(train[cols],train.target)
            for month,mt in test.groupby(test.time.dt.to_period("M"), observed=True):
                probs=model.predict_proba(mt[cols]); classes=model.named_steps["logisticregression"].classes_
                monthly.append({"year":year,"month":str(month),"model":name,"n":len(mt),
                    "logloss":log_loss(mt.target,probs,labels=classes),
                    "balanced_accuracy":balanced_accuracy_score(mt.target,classes[np.argmax(probs,axis=1)])})
    pd.DataFrame(summaries).to_csv(out/"round28_ablation_summary.csv",index=False)
    pd.DataFrame(monthly).to_csv(out/"round28_monthly.csv",index=False)
    non=[]
    for phase in range(6):
        d6=d.iloc[phase::6].copy()
        for year in (2025,2026):
            start=pd.Timestamp(f"{year}-01-01",tz="UTC")
            train=d6[d6.time+pd.Timedelta(hours=24)<start]
            test=d6[(d6.time>=start)&(d6.time<pd.Timestamp(f"{year+1}-01-01",tz="UTC"))]
            for name in ("parent_only","all_current","all_path"):
                ll,ba=fit_eval(train,test,models[name])
                non.append({"phase":phase,"year":year,"model":name,"n_train":len(train),"n_test":len(test),
                            "logloss":ll,"balanced_accuracy":ba})
    pd.DataFrame(non).to_csv(out/"round28_nonoverlap.csv",index=False)
    print("samples",len(d),"years",d.year.value_counts().sort_index().to_dict())
    print(pd.DataFrame(summaries).to_string(index=False))
    print(pd.DataFrame(non).to_string(index=False))
    m=pd.DataFrame(monthly)
    for year in (2025,2026):
        p=m[m.year==year].pivot(index="month",columns="model",values="logloss")
        print(f"MONTHLY DELTA {year}: all_path - all_current")
        print((p["all_path"]-p["all_current"]).round(4).to_string())

if __name__=="__main__": main()
