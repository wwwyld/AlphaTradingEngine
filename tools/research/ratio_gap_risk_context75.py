#!/usr/bin/env python3
"""Round 75: time-split test of absolute crowd-gap path as transition-risk context."""
import json, random
from collections import defaultdict
from pathlib import Path

ROOT = Path("/tmp/round73")
SOURCE = ROOT / "round73-results.json"
OUT = ROOT / "round75-risk-context-results.json"
BOOTSTRAPS = 2000
SEED = 20261225

def auc(labels, scores):
    pairs = sorted(zip(scores, labels), key=lambda x: x[0])
    n_pos = sum(labels)
    n_neg = len(labels) - n_pos
    if not n_pos or not n_neg:
        return None
    rank_sum = 0.0
    i = 0
    while i < len(pairs):
        j = i + 1
        while j < len(pairs) and pairs[j][0] == pairs[i][0]:
            j += 1
        avg_rank = ((i + 1) + j) / 2.0
        rank_sum += avg_rank * sum(label for _, label in pairs[i:j])
        i = j
    return (rank_sum - n_pos * (n_pos + 1) / 2.0) / (n_pos * n_neg)

def balanced_accuracy(labels, scores, threshold):
    pred = [score > threshold for score in scores]
    positives = [i for i, y in enumerate(labels) if y == 1]
    negatives = [i for i, y in enumerate(labels) if y == 0]
    tpr = sum(pred[i] for i in positives) / len(positives)
    tnr = sum(not pred[i] for i in negatives) / len(negatives)
    return (tpr + tnr) / 2.0, tpr, tnr

def fit_threshold(train, feature):
    scores, labels = [], []
    for row in train:
        scores.extend([row["event_" + feature], row["control_" + feature]])
        labels.extend([1, 0])
    best = None
    for threshold in sorted(set(scores)):
        bacc, tpr, tnr = balanced_accuracy(labels, scores, threshold)
        youden_j = tpr + tnr - 1.0
        candidate = (youden_j, threshold, bacc, tpr, tnr)
        if best is None or candidate[0] > best[0]:
            best = candidate
    return {"youden_j": best[0], "threshold": best[1],
            "balanced_accuracy": best[2], "sensitivity": best[3],
            "specificity": best[4], "n_pairs": len(train),
            "n_dates": len(set(x["day"] for x in train))}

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
        a = auc(y, s)
        ba, _, _ = balanced_accuracy(y, s, threshold)
        if a is not None:
            boot_auc.append(a)
            boot_bacc.append(ba)
    boot_auc.sort()
    boot_bacc.sort()
    def ci(values):
        return [values[int(0.025 * len(values))],
                values[min(len(values)-1, int(0.975 * len(values)))]]
    paired = [row["event_" + feature] - row["control_" + feature] for row in rows]
    return {
        "n_pairs": len(rows), "n_dates": len(dates),
        "auc": base_auc, "auc_date_bootstrap_95ci": ci(boot_auc),
        "balanced_accuracy": bacc, "balanced_accuracy_date_bootstrap_95ci": ci(boot_bacc),
        "sensitivity": tpr, "specificity": tnr,
        "event_feature_exceeds_control": sum(x > 0 for x in paired),
        "event_feature_below_control": sum(x < 0 for x in paired),
        "median_paired_difference": sorted(paired)[len(paired)//2] if len(paired)%2 else
            (sorted(paired)[len(paired)//2-1] + sorted(paired)[len(paired)//2])/2,
    }

def main():
    if not SOURCE.exists():
        raise RuntimeError("Round 73 result is missing; run Round 73 first")
    source = json.loads(SOURCE.read_text())
    rows = []
    for day, daily in source["days"].items():
        for pair in daily["pairs"]:
            rows.append({
                "day": day, "year": day[:4],
                "event_path": pair["event_path"], "control_path": pair["control_path"],
                "event_net": pair["event_net"], "control_net": pair["control_net"]
            })
    train = [x for x in rows if x["year"] == "2024"]
    test = [x for x in rows if x["year"] in ("2025", "2026")]
    rng = random.Random(SEED)
    result = {
        "round": 75,
        "question": "Can absolute pre-onset crowd-composition path variation distinguish transition windows from matched stable-state controls in later years?",
        "design": "Fit a single threshold on 2024 matched pairs by maximizing Youden J; freeze it; evaluate 2025-2026. Date-cluster bootstrap preserves within-date pairing.",
        "sample": {"all_pairs": len(rows), "train_2024_pairs": len(train),
                   "test_2025_2026_pairs": len(test),
                   "test_dates": len(set(x["day"] for x in test))},
        "features": {
            "path": "sum(abs(G[t]-G[t-1])) over the 30m-to-5m pre-onset lead window",
            "net": "abs(G[-5m]-G[-30m]) over the same lead window"
        },
        "by_feature": {},
        "by_test_year": {},
        "limitations": [
            "This is a time-split secondary analysis of the same selected 82 matched pairs used in Round 73/74, not an independent event census.",
            "2024 contains only 26 matched pairs and 15 dates; threshold selection can be unstable.",
            "A classifier separating selected transition windows from matched controls is not a live alert precision/recall estimate and is not a trade return.",
            "Metrics field mapping and historical earliest-public-availability remain uncertified; this feature is not PIT-approved."
        ]
    }
    for feature in ("path", "net"):
        fitted = fit_threshold(train, feature)
        result["by_feature"][feature] = {
            "training_threshold_2024": fitted,
            "out_of_sample_2025_2026": evaluate(test, feature, fitted["threshold"], rng)
        }
        for year in ("2025", "2026"):
            subset = [x for x in test if x["year"] == year]
            result["by_test_year"].setdefault(year, {})[feature] = evaluate(
                subset, feature, fitted["threshold"], rng)
    OUT.write_text(json.dumps(result, indent=2))
    print(json.dumps(result, indent=2))

if __name__ == "__main__":
    main()
