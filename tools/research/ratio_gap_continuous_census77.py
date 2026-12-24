#!/usr/bin/env python3
"""Round 77: continuous three-year event census for crowd-instability features.

Archive-only descriptive research. This does not certify historical public availability
or archive-to-REST field semantics and must not be used for strategy execution.
"""
import csv, io, json, math, random, time, hashlib, urllib.error, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor, as_completed
from collections import defaultdict
from datetime import date, datetime, timedelta, timezone
from pathlib import Path

BASE = "https://data.binance.vision/data/futures/um/daily"
SYMBOL = "BTCUSDT"
START = date(2024, 1, 1)
END = date(2026, 12, 17)
WORKERS = 12
BOOTSTRAPS = 1000
SEED = 20261227
FIELDS = (
    "count_long_short_ratio",
    "count_toptrader_long_short_ratio",
    "sum_toptrader_long_short_ratio",
)
BASE_FEATURES = ("position_account_gap", "composite_G", "cohort_disagreement_norm")
FEATURES = BASE_FEATURES + tuple(x + "_lag1" for x in BASE_FEATURES)
OUTDIR = Path("/tmp/round77")
OUTDIR.mkdir(parents=True, exist_ok=True)

def get_bytes(url, retries=3):
    req = urllib.request.Request(url, headers={"User-Agent": "AlphaTradingEngine-G29-Round77/1.0"})
    for attempt in range(retries + 1):
        try:
            with urllib.request.urlopen(req, timeout=45) as response:
                return response.read()
        except urllib.error.HTTPError as exc:
            if exc.code == 404:
                return None
            if exc.code in (429, 500, 502, 503, 504) and attempt < retries:
                time.sleep(1.0 * (attempt + 1))
                continue
            raise
        except (urllib.error.URLError, TimeoutError):
            if attempt >= retries:
                raise
            time.sleep(1.0 * (attempt + 1))
    return None

def checked_archive(url):
    payload = get_bytes(url)
    if payload is None:
        return None, None
    checksum_payload = get_bytes(url + ".CHECKSUM")
    if checksum_payload is None:
        raise RuntimeError("Missing publisher checksum: " + url)
    expected = checksum_payload.decode("utf-8").strip().split()[0].lower()
    actual = hashlib.sha256(payload).hexdigest()
    if expected != actual:
        raise RuntimeError("Publisher checksum mismatch: " + url)
    return payload, actual

def parse_time(value):
    stamp = str(value)
    if stamp.isdigit():
        return int(stamp)
    dt = datetime.fromisoformat(stamp.replace("Z", "+00:00"))
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=timezone.utc)
    return int(dt.timestamp() * 1000)

def parse_metrics(payload):
    with zipfile.ZipFile(io.BytesIO(payload)) as archive:
        name = next(x for x in archive.namelist() if x.endswith(".csv"))
        rows = csv.DictReader(io.TextIOWrapper(archive.open(name), encoding="utf-8-sig"))
        out = {}
        for row in rows:
            try:
                t = parse_time(row["create_time"])
                raw = [float(row[field]) for field in FIELDS]
                if not all(math.isfinite(v) and v > 0 for v in raw):
                    continue
                g, a, p = [math.log(v) for v in raw]
                account_gap = a - g
                position_gap = p - a
                out[t] = {
                    "global_log": g,
                    "top_account_log": a,
                    "top_position_log": p,
                    "account_gap": account_gap,
                    "position_account_gap": position_gap,
                    "composite_G": p - 0.5 * (g + a),
                    "cohort_disagreement_norm": math.sqrt(account_gap**2 + position_gap**2),
                }
            except (KeyError, ValueError, TypeError, OverflowError):
                continue
        return out

def parse_klines(payload):
    with zipfile.ZipFile(io.BytesIO(payload)) as archive:
        name = next(x for x in archive.namelist() if x.endswith(".csv"))
        rows = csv.reader(io.TextIOWrapper(archive.open(name), encoding="utf-8-sig"))
        out = []
        for row in rows:
            try:
                t, close = int(row[0]), float(row[4])
                if close > 0 and math.isfinite(close):
                    out.append((t, close))
            except (ValueError, TypeError, IndexError):
                continue
        return out

def fetch_day(day):
    stamp = day.isoformat()
    metrics_url = f"{BASE}/metrics/{SYMBOL}/{SYMBOL}-metrics-{stamp}.zip"
    kline_url = f"{BASE}/klines/{SYMBOL}/5m/{SYMBOL}-5m-{stamp}.zip"
    mb, mh = checked_archive(metrics_url)
    kb, kh = checked_archive(kline_url)
    if mb is None or kb is None:
        return {"day": stamp, "missing": True,
                "metrics_missing": mb is None, "klines_missing": kb is None}
    return {
        "day": stamp, "missing": False,
        "metrics_hash": mh, "klines_hash": kh,
        "metrics": parse_metrics(mb), "klines": parse_klines(kb)
    }

def auc(labels, scores):
    ranked = sorted(zip(scores, labels), key=lambda x: x[0])
    positives = sum(labels)
    negatives = len(labels) - positives
    if positives == 0 or negatives == 0:
        return None
    rank_sum = 0.0
    i = 0
    while i < len(ranked):
        j = i + 1
        while j < len(ranked) and ranked[j][0] == ranked[i][0]:
            j += 1
        avg_rank = ((i + 1) + j) / 2.0
        rank_sum += avg_rank * sum(y for _, y in ranked[i:j])
        i = j
    return (rank_sum - positives * (positives + 1) / 2.0) / (positives * negatives)

def balanced_accuracy(labels, scores, threshold):
    pred = [score > threshold for score in scores]
    positives = [i for i, y in enumerate(labels) if y == 1]
    negatives = [i for i, y in enumerate(labels) if y == 0]
    tpr = sum(pred[i] for i in positives) / len(positives)
    tnr = sum(not pred[i] for i in negatives) / len(negatives)
    return (tpr + tnr) / 2.0, tpr, tnr

def fit_threshold(rows, feature):
    rows = [row for row in rows if row.get("event_" + feature) is not None and row.get("control_" + feature) is not None]
    scores, labels = [], []
    for row in rows:
        scores.extend([row["event_" + feature], row["control_" + feature]])
        labels.extend([1, 0])
    best = None
    for threshold in sorted(set(scores)):
        bacc, tpr, tnr = balanced_accuracy(labels, scores, threshold)
        j = tpr + tnr - 1.0
        if best is None or j > best[0]:
            best = (j, threshold, bacc, tpr, tnr)
    return {"youden_j": best[0], "threshold": best[1],
            "balanced_accuracy": best[2], "sensitivity": best[3],
            "specificity": best[4], "n_pairs": len(rows),
            "n_dates": len(set(x["day"] for x in rows))}

def evaluate(rows, feature, threshold, rng):
    rows = [row for row in rows if row.get("event_" + feature) is not None and row.get("control_" + feature) is not None]
    scores, labels = [], []
    by_day = defaultdict(list)
    for row in rows:
        scores.extend([row["event_" + feature], row["control_" + feature]])
        labels.extend([1, 0])
        by_day[row["day"]].append(row)
    bacc, tpr, tnr = balanced_accuracy(labels, scores, threshold)
    base_auc = auc(labels, scores)
    dates = sorted(by_day)
    boot_auc, boot_bacc = [], []
    for _ in range(BOOTSTRAPS):
        sample = []
        for day in (rng.choice(dates) for _ in dates):
            sample.extend(by_day[day])
        s, y = [], []
        for row in sample:
            s.extend([row["event_" + feature], row["control_" + feature]])
            y.extend([1, 0])
        boot_auc.append(auc(y, s))
        boot_bacc.append(balanced_accuracy(y, s, threshold)[0])
    boot_auc.sort()
    boot_bacc.sort()
    ci = lambda x: [x[int(0.025*len(x))], x[min(len(x)-1, int(0.975*len(x)))]]
    paired = [x["event_" + feature] - x["control_" + feature] for x in rows]
    paired.sort()
    median = paired[len(paired)//2] if len(paired)%2 else (paired[len(paired)//2-1]+paired[len(paired)//2])/2
    return {"n_pairs": len(rows), "n_dates": len(dates), "auc": base_auc,
            "auc_date_bootstrap_95ci": ci(boot_auc),
            "balanced_accuracy": bacc,
            "balanced_accuracy_date_bootstrap_95ci": ci(boot_bacc),
            "sensitivity": tpr, "specificity": tnr,
            "event_path_exceeds_control": sum(x > 0 for x in paired),
            "event_path_below_control": sum(x < 0 for x in paired),
            "median_paired_difference": median}

def main():
    days = []
    d = START
    while d <= END:
        days.append(d)
        d += timedelta(days=1)
    fetched = {}
    errors = []
    with ThreadPoolExecutor(max_workers=WORKERS) as pool:
        futures = {pool.submit(fetch_day, day): day for day in days}
        for future in as_completed(futures):
            day = futures[future]
            try:
                fetched[day.isoformat()] = future.result()
            except Exception as exc:
                errors.append({"day": day.isoformat(), "error": str(exc)})
    ordered_days = [fetched.get(day.isoformat()) for day in days]
    available = [x for x in ordered_days if x and not x["missing"]]
    missing = [x for x in ordered_days if not x or x["missing"]]
    if errors:
        raise RuntimeError("Daily archive fetch/parse errors: " + json.dumps(errors[:20]))
    if len(available) < len(days) * 0.995:
        raise RuntimeError(f"Coverage too low: {len(available)}/{len(days)} daily archive pairs available")

    candles = []
    metrics = {}
    provenance = {}
    for day_data in available:
        metrics.update(day_data["metrics"])
        candles.extend((t, close, day_data["day"]) for t, close in day_data["klines"])
        provenance[day_data["day"]] = {
            "metrics_sha256": day_data["metrics_hash"],
            "klines_sha256": day_data["klines_hash"]
        }
    candles.sort(key=lambda x: x[0])
    # Remove duplicate candle timestamps deterministically.
    dedup = {}
    for t, close, day in candles:
        dedup[t] = (close, day)
    candles = [(t, dedup[t][0], dedup[t][1]) for t in sorted(dedup)]
    closes = [x[1] for x in candles]
    rows = []
    aligned = 0
    eligible_candles = 0
    for i, (t, close, day) in enumerate(candles):
        if i < 12:
            continue
        if any(candles[q][0] - candles[q-1][0] != 300000 for q in range(i-11, i+1)):
            continue
        eligible_candles += 1
        raw = metrics.get(t)
        if raw is None:
            continue
        aligned += 1
        ret = close / closes[i-12] - 1.0
        log_returns = [math.log(closes[q] / closes[q-1]) for q in range(i-11, i+1)]
        rv = math.sqrt(sum(x*x for x in log_returns))
        state = "up" if ret > 0.005 else ("down" if ret < -0.005 else "range")
        rows.append({"t": t, "day": day, "state": state, "ret": ret,
                     "absret": abs(ret), "rv": rv, **raw})
    rows.sort(key=lambda x: x["t"])
    if not rows:
        raise RuntimeError("No aligned continuous rows after parsing")
    # Freeze matching scales on 2024 only; do not let later-year distributions
    # influence the OOS event/control matching distance.
    scaler_rows = [x for x in rows if x["day"].startswith("2024")]
    if not scaler_rows:
        raise RuntimeError("No 2024 rows available to fit matching scaler")
    rv_mean = sum(x["rv"] for x in scaler_rows) / len(scaler_rows)
    ar_mean = sum(x["absret"] for x in scaler_rows) / len(scaler_rows)
    rv_sd = math.sqrt(sum((x["rv"]-rv_mean)**2 for x in scaler_rows)/len(scaler_rows)) or 1.0
    ar_sd = math.sqrt(sum((x["absret"]-ar_mean)**2 for x in scaler_rows)/len(scaler_rows)) or 1.0

    events = []
    for i in range(6, len(rows)-27):
        if rows[i]["t"]-rows[i-1]["t"] != 300000:
            continue
        if any(rows[q]["t"]-rows[q-1]["t"] != 300000 for q in (i-2, i-1, i+1, i+2)):
            continue
        old, new = rows[i-1]["state"], rows[i]["state"]
        if new == old or rows[i+1]["state"] != new or rows[i+2]["state"] != new:
            continue
        if rows[i-2]["state"] != old or rows[i-3]["state"] != old:
            continue
        if events and i - events[-1]["i"] < 27:
            continue
        events.append({"i": i, "day": rows[i]["day"], "old": old, "new": new,
                       "rv": rows[i]["rv"], "absret": rows[i]["absret"]})

    event_indices = [x["i"] for x in events]
    candidates = []
    day_indices = defaultdict(list)
    for i, row in enumerate(rows):
        day_indices[row["day"]].append(i)
    for ei, event in enumerate(events):
        for j in day_indices[event["day"]]:
            if j < 6 or j >= len(rows)-27:
                continue
            if rows[j-1]["state"] != event["old"]:
                continue
            if any(rows[q]["day"] != event["day"] or rows[q]["state"] != event["old"] or
                   rows[q]["t"]-rows[q-1]["t"] != 300000
                   for q in range(j-6, j+28)):
                continue
            if any(abs(j-v) < 27 for v in event_indices):
                continue
            distance = math.sqrt(((rows[j]["rv"]-event["rv"])/rv_sd)**2 +
                                 ((rows[j]["absret"]-event["absret"])/ar_sd)**2)
            candidates.append((distance, ei, j))
    used_events, used_controls, pairs = set(), [], []
    for distance, ei, j in sorted(candidates):
        if ei in used_events or any(abs(j-v) < 34 for v in used_controls):
            continue
        used_events.add(ei)
        used_controls.append(j)
        event = events[ei]
        pair = {"day": event["day"], "year": event["day"][:4],
                "from_to": event["old"] + "->" + event["new"],
                "event_i": event["i"], "control_i": j, "match_distance": distance}
        for feature in BASE_FEATURES:
            pair["event_" + feature] = sum(abs(rows[q][feature]-rows[q-1][feature])
                                           for q in range(event["i"]-5, event["i"]))
            pair["control_" + feature] = sum(abs(rows[q][feature]-rows[q-1][feature])
                                             for q in range(j-5, j))
            lag_name = feature + "_lag1"
            if event["i"] >= 7 and j >= 7:
                pair["event_" + lag_name] = sum(abs(rows[q][feature]-rows[q-1][feature])
                                                for q in range(event["i"]-6, event["i"]-1))
                pair["control_" + lag_name] = sum(abs(rows[q][feature]-rows[q-1][feature])
                                                  for q in range(j-6, j-1))
            else:
                pair["event_" + lag_name] = None
                pair["control_" + lag_name] = None
        pairs.append(pair)

    result = {
        "round": 77,
        "method": "continuous daily archive census; 1h price-state transitions; same-day stable-state controls matched on realized volatility and absolute return using 2024-frozen scaling; frozen 2024 thresholds tested on 2025-2026",
        "matching_scaler_fit_year": "2024",
        "period": {"start": START.isoformat(), "end": END.isoformat()},
        "data_quality": {
            "expected_days": len(days), "available_archive_pairs": len(available),
            "missing_days": [x["day"] if x else "unknown" for x in missing],
            "daily_archive_errors": errors,
            "publisher_checksum_verified_archives": 2*len(available),
            "deduplicated_5m_candles": len(candles),
            "eligible_contiguous_5m_candles": eligible_candles,
            "metrics_aligned_rows": aligned,
            "metrics_alignment_rate": aligned/eligible_candles if eligible_candles else None
        },
        "provenance": provenance,
        "summary": {
            "aligned_rows": len(rows), "confirmed_transitions": len(events),
            "matched_events": len(pairs),
            "match_coverage": len(pairs)/len(events) if events else None,
            "valid_dates": len(set(x["day"] for x in pairs)),
            "control_reuse": len(pairs)-len(set(x["control_i"] for x in pairs)),
            "year_event_counts": {year: sum(1 for x in events if rows[x["i"]]["day"].startswith(year))
                                  for year in ("2024","2025","2026")},
            "year_match_counts": {year: sum(1 for x in pairs if x["year"] == year)
                                  for year in ("2024","2025","2026")}
        },
        "feature_timing": {
            "base": "archive metric values aligned to the same 5m row as the price-state timestamp; period-end/publication semantics are not certified",
            "lag1": "same feature path shifted one 5m row earlier (one full 5m conservative delay); this is a robustness test, not proof of actual availability"
        },
        "by_feature": {},
        "pairs": pairs,
        "limitations": [
            "This is archive-only research. Metrics archive field semantics and earliest public availability are not certified by publisher checksums.",
            "Daily matching and event definitions are researcher-defined; matching coverage and selection must be reported.",
            "AUC distinguishes selected transition windows from matched stable controls; it is not live alert precision or trading return.",
            "Thresholds are selected on 2024 and tested on later years, but this is still one historical split and needs rolling-origin replication.",
            "A one-bar lag is only a conservative timing sensitivity test; it does not establish actual publication latency or endpoint timestamp semantics.",
            "No strategy integration or C-group backtest is authorized until PIT availability and archive/REST mappings are independently certified."
        ]
    }
    train = [x for x in pairs if x["year"] == "2024"]
    test = [x for x in pairs if x["year"] in ("2025", "2026")]
    rng = random.Random(SEED)
    for feature in FEATURES:
        fitted = fit_threshold(train, feature)
        result["by_feature"][feature] = {
            "training_threshold_2024": fitted,
            "out_of_sample_2025_2026": evaluate(test, feature, fitted["threshold"], rng),
            "by_year": {}
        }
        for year in ("2025", "2026"):
            subset = [x for x in test if x["year"] == year]
            result["by_feature"][feature]["by_year"][year] = evaluate(
                subset, feature, fitted["threshold"], rng)
    output = OUTDIR / "round77-continuous-census.json"
    output.write_text(json.dumps(result, indent=2))
    print(json.dumps({k:v for k,v in result.items() if k not in ("pairs","provenance")}, indent=2))
    print("FULL_RESULT=" + str(output))

if __name__ == "__main__":
    main()
