#!/usr/bin/env python3
"""Round 76: decompose the crowd-instability path signal by cohort component."""
import csv, io, json, math, random, zipfile
from datetime import datetime, timezone
from collections import defaultdict
from pathlib import Path

ROOT = Path("/tmp/round73")
SOURCE = ROOT / "round73-results.json"
OUT = ROOT / "round76-component-decomposition.json"
BOOTSTRAPS = 2000
SEED = 20261226
FIELDS = (
    "count_long_short_ratio",
    "count_toptrader_long_short_ratio",
    "sum_toptrader_long_short_ratio",
)

def load_rows(day):
    metrics_path = ROOT / f"BTCUSDT-metrics-{day}.zip"
    klines_path = ROOT / f"BTCUSDT-5m-{day}.zip"
    with zipfile.ZipFile(metrics_path) as z:
        name = next(x for x in z.namelist() if x.endswith(".csv"))
        metric_rows = list(csv.DictReader(io.TextIOWrapper(z.open(name), encoding="utf-8-sig")))
    values = {}
    for row in metric_rows:
        try:
            stamp = str(row["create_time"])
            if stamp.isdigit():
                t = int(stamp)
            else:
                dt = datetime.fromisoformat(stamp.replace("Z", "+00:00"))
                if dt.tzinfo is None:
                    dt = dt.replace(tzinfo=timezone.utc)
                t = int(dt.timestamp() * 1000)
            raw = [float(row[field]) for field in FIELDS]
            if t is None or not all(math.isfinite(x) and x > 0 for x in raw):
                continue
            g, a, p = [math.log(x) for x in raw]
            account_gap = a - g
            position_gap = p - a
            values[t] = {
                "global_log": g,
                "top_account_log": a,
                "top_position_log": p,
                "account_gap": account_gap,
                "position_account_gap": position_gap,
                "composite_G": p - 0.5 * (g + a),
                "cohort_disagreement_norm": math.sqrt(account_gap**2 + position_gap**2),
            }
        except (KeyError, ValueError, TypeError):
            continue
    with zipfile.ZipFile(klines_path) as z:
        name = next(x for x in z.namelist() if x.endswith(".csv"))
        candle_rows = list(csv.reader(io.TextIOWrapper(z.open(name), encoding="utf-8-sig")))
    candles = []
    for row in candle_rows:
        try:
            t, close = int(row[0]), float(row[4])
            if close > 0:
                candles.append((t, close))
        except (ValueError, TypeError, IndexError):
            continue
    candles.sort()
    closes = [x[1] for x in candles]
    valid_price_times = set()
    for i, (t, close) in enumerate(candles):
        if i < 12:
            continue
        ret = close / closes[i-12] - 1
        state = "up" if ret > 0.005 else ("down" if ret < -0.005 else "range")
        valid_price_times.add(t)
    return [{**values[t], "t": t} for t in sorted(values) if t in valid_price_times]

def path_value(rows, feature, start, end):
    return sum(abs(rows[i][feature] - rows[i-1][feature])
               for i in range(start+1, end+1))

def auc(labels, scores):
    ranked = sorted(zip(scores, labels), key=lambda x: x[0])
    positives = sum(labels)
    negatives = len(labels) - positives
    if not positives or not negatives:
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
    pos = [i for i, y in enumerate(labels) if y == 1]
    neg = [i for i, y in enumerate(labels) if y == 0]
    tpr = sum(pred[i] for i in pos) / len(pos)
    tnr = sum(not pred[i] for i in neg) / len(neg)
    return (tpr + tnr) / 2.0, tpr, tnr

def fit_threshold(rows, feature):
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
    if not SOURCE.exists():
        raise RuntimeError("Round 73 result is missing")
    base = json.loads(SOURCE.read_text())
    feature_names = [
        "global_log", "top_account_log", "top_position_log",
        "account_gap", "position_account_gap", "composite_G",
        "cohort_disagreement_norm"
    ]
    rows = []
    for day, daily in base["days"].items():
        aligned = load_rows(day)
        for pair in daily["pairs"]:
            ei, ci = pair["event_i"], pair["control_i"]
            record = {"day": day, "year": day[:4]}
            for feature in feature_names:
                record["event_" + feature] = path_value(aligned, feature, ei-6, ei-1)
                record["control_" + feature] = path_value(aligned, feature, ci-6, ci-1)
            rows.append(record)
    train = [x for x in rows if x["year"] == "2024"]
    test = [x for x in rows if x["year"] in ("2025", "2026")]
    rng = random.Random(SEED)
    result = {
        "round": 76,
        "question": "Which crowd cohort component contributes most to the non-directional pre-transition path signal?",
        "design": "Same 82 Round73 matched pairs; train thresholds on 2024 only, freeze and test 2025-2026; date-cluster bootstrap.",
        "sample": {"all_pairs": len(rows), "train_2024_pairs": len(train),
                   "test_2025_2026_pairs": len(test),
                   "test_dates": len(set(x["day"] for x in test))},
        "features": {
            "global_log": "log(global account long/short ratio)",
            "top_account_log": "log(top trader account long/short ratio)",
            "top_position_log": "log(top trader position long/short ratio)",
            "account_gap": "top trader account log-ratio minus global account log-ratio",
            "position_account_gap": "top trader position log-ratio minus top trader account log-ratio",
            "composite_G": "top position minus mean(global account, top account)",
            "cohort_disagreement_norm": "sqrt(account_gap^2 + position_account_gap^2)"
        },
        "by_feature": {},
        "limitations": [
            "Secondary decomposition on the same selected 82 Round73/74 matched pairs; not an independent event census.",
            "Seven candidate features create multiple-comparison risk; no feature is promoted from this analysis alone.",
            "2024 threshold training has only 26 pairs across 15 dates.",
            "This distinguishes selected event windows from matched controls, not live alert precision or trading returns.",
            "Metrics field mapping and earliest historical public availability remain uncertified."
        ]
    }
    for feature in feature_names:
        threshold = fit_threshold(train, feature)
        result["by_feature"][feature] = {
            "training_threshold_2024": threshold,
            "out_of_sample_2025_2026": evaluate(test, feature, threshold["threshold"], rng)
        }
    OUT.write_text(json.dumps(result, indent=2))
    print(json.dumps(result, indent=2))

if __name__ == "__main__":
    main()
