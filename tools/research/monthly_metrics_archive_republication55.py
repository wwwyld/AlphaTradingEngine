#!/usr/bin/env python3
"""Summarize monthly sampled BTCUSDT Metrics object publication revisions."""
import hashlib,json,re
from pathlib import Path
ROOT=Path("/tmp/round55-data")
out=[]
for p in sorted(ROOT.glob("BTCUSDT-metrics-*.zip")):
 raw=p.read_bytes();sha=hashlib.sha256(raw).hexdigest()
 checksum=Path(str(p)+".CHECKSUM").read_text().strip()
 headers=Path(str(p)+".headers").read_text(errors="replace")
 def h(name):
  m=re.findall(rf"(?im)^{re.escape(name)}:\s*(.+)$",headers)
  return m[-1].strip() if m else None
 out.append({"file":p.name,"sha256":sha,"checksum_matches":sha.lower()==checksum.split()[0].lower(),
  "last_modified":h("Last-Modified"),"etag":h("ETag"),"content_length":h("Content-Length")})
 print(json.dumps(out,indent=2))
