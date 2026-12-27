#!/usr/bin/env python3
"""Probe documented Binance USD-M Futures REST base hosts and public market-data endpoints."""
import json,urllib.error,urllib.parse,urllib.request
from datetime import datetime,timezone,timedelta
hosts=["fapi.binance.com","fapi1.binance.com","fapi2.binance.com","fapi3.binance.com"]
endpoints={
 "openInterestHist":("openInterestHist",{"symbol":"BTCUSDT","period":"5m","limit":"2"}),
 "globalLongShortAccountRatio":("globalLongShortAccountRatio",{"symbol":"BTCUSDT","period":"5m","limit":"2"}),
 "topLongShortPositionRatio":("topLongShortPositionRatio",{"symbol":"BTCUSDT","period":"5m","limit":"2"}),
 "takerlongshortRatio":("takerlongshortRatio",{"symbol":"BTCUSDT","period":"5m","limit":"2"})}
out=[]
for host in hosts:
 for name,(path,params) in endpoints.items():
  url=f"https://{host}/futures/data/{path}?"+urllib.parse.urlencode(params)
  req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-research/1.0"})
  item={"host":host,"endpoint":name}
  try:
   with urllib.request.urlopen(req,timeout=15) as r:
    body=r.read()
    item.update({"status":r.status,"content_type":r.headers.get("Content-Type"),
     "date":r.headers.get("Date"),"body_prefix":body[:300].decode("utf-8","replace")})
  except urllib.error.HTTPError as e:
   body=e.read()
   item.update({"status":e.code,"date":e.headers.get("Date"),
    "body_prefix":body[:300].decode("utf-8","replace")})
  except Exception as e:item.update({"error":type(e).__name__+": "+str(e)})
  out.append(item)
print(json.dumps(out,indent=2))
