#!/usr/bin/env python3
"""Summarize publisher checksums and HTTP object-version headers for current BTCUSDT Metrics archives."""
import hashlib,json,re
from pathlib import Path
ROOT=Path("/tmp/round54-data")
out=[]
for p in sorted(ROOT.glob("BTCUSDT-metrics-*.zip")):
 day=p.stem.rsplit("-",3)[-3:]
 raw=p.read_bytes();sha=hashlib.sha256(raw).hexdigest()
 checksum=Path(str(p)+".CHECKSUM").read_text().strip()
 headers=Path(str(p)+".headers").read_text(errors="replace")
 def h(name):
  m=re.findall(rf"(?im)^{re.escape(name)}:\s*(.+)$",headers)
  return m[-1].strip() if m else None
 out.append({"file":p.name,"download_sha256":sha,"publisher_checksum":checksum,
  "checksum_matches":sha.lower()==checksum.split()[0].lower(),
  "http_statuses":re.findall(r"(?m)^HTTP/[^\r\n]+",headers),
  "last_modified":h("Last-Modified"),"etag":h("ETag"),
  "date":h("Date"),"content_length":h("Content-Length")})
print(json.dumps(out,indent=2))
