#!/usr/bin/env python3
"""Round 41 remote GitHub Actions sample archive audit (stdlib only)."""
import argparse, csv, hashlib, json, zipfile
from pathlib import Path
from datetime import datetime, timezone

KLINE_COLUMNS = ["open_time","open","high","low","close","volume","close_time",
                 "quote_asset_volume","number_of_trades","taker_buy_base_asset_volume",
                 "taker_buy_quote_asset_volume","ignore"]

def digest(p):
    h=hashlib.sha256()
    with p.open("rb") as f:
        for b in iter(lambda:f.read(1024*1024),b""): h.update(b)
    return h.hexdigest()

def to_utc(v):
    try:
        n=int(v)
        unit="us" if n>10**14 else "ms"
        return datetime.fromtimestamp(n/(1_000_000 if unit=="us" else 1000),tz=timezone.utc)
    except Exception:
        try: return datetime.fromisoformat(v.replace("Z","+00:00")).astimezone(timezone.utc)
        except Exception: return None

def audit_zip(p):
    checksum=p.with_name(p.name+".CHECKSUM")
    expected=None
    if checksum.exists():
        expected=checksum.read_text().strip().split()[0]
    actual=digest(p)
    out={"file":p.name,"bytes":p.stat().st_size,"sha256":actual,
         "checksum_file_present":checksum.exists(),
         "official_checksum":expected,"checksum_match":(actual==expected) if expected else None}
    with zipfile.ZipFile(p) as z:
        members=[n for n in z.namelist() if n.lower().endswith(".csv")]
        out["zip_members"]=z.namelist()
        if len(members)!=1:
            out["parse_error"]=f"expected one CSV, found {members}"
            return out
        with z.open(members[0]) as raw:
            rows=list(csv.reader((line.decode("utf-8-sig") for line in raw)))
        out["rows_including_header_or_data"]=len(rows)
        if not rows: return out
        kind="metrics" if "-metrics-" in p.name else "klines" if "-5m-" in p.name else "funding"
        if kind=="klines":
            if rows and rows[0] and rows[0][0].strip().lower() in ("open_time", "open time"):
                headers=rows[0]
                data=rows[1:]
            else:
                headers=KLINE_COLUMNS
                data=rows
            tcol=0
        elif kind=="metrics":
            headers=rows[0]
            data=rows[1:]
            tcol=next((i for i,h in enumerate(headers) if h.lower() in ("create_time","timestamp","time")),None)
        else:
            headers=rows[0]
            data=rows[1:]
            tcol=next((i for i,h in enumerate(headers) if h.lower() in ("fundingtime","funding_time","calc_time","timestamp","time")),None)
        out["schema"]=headers
        out["data_rows"]=len(data)
        if tcol is None:
            out["timestamp_audit"]="NO_RECOGNIZED_TIME_COLUMN"
            return out
        ts=[to_utc(r[tcol]) if len(r)>tcol else None for r in data]
        valid=sorted(x for x in ts if x is not None)
        out["timestamp_audit"]={
            "parse_failures":sum(x is None for x in ts),
            "duplicate_timestamps":len(valid)-len(set(valid)),
            "first_utc":valid[0].isoformat() if valid else None,
            "last_utc":valid[-1].isoformat() if valid else None}
        if kind in ("metrics","klines"):
            secs=[(b-a).total_seconds() for a,b in zip(valid,valid[1:])]
            from collections import Counter
            out["timestamp_audit"]["interval_seconds_counts"]={str(k):v for k,v in Counter(secs).most_common(8)}
            out["timestamp_audit"]["non_300s_intervals"]=sum(x!=300 for x in secs)
        return out

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--data-dir",required=True,type=Path)
    ap.add_argument("--output",required=True,type=Path)
    a=ap.parse_args()
    files=sorted(a.data_dir.glob("*.zip"))
    result={"audit_utc":datetime.now(timezone.utc).isoformat(),"files":[audit_zip(p) for p in files]}
    a.output.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n")
    print(json.dumps(result,indent=2,ensure_ascii=False))
if __name__=="__main__": main()
