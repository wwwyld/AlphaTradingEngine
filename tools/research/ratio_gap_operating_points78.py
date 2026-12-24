#!/usr/bin/env python3
"""Round 78: test sensitivity/specificity trade-offs for a non-directional crowd risk gate."""
import json
from pathlib import Path

SOURCE = Path("/tmp/round77/round77-continuous-census.json")
OUTDIR = Path("/tmp/round78")
OUTDIR.mkdir(parents=True, exist_ok=True)
TARGET_SENSITIVITIES = (0.60, 0.70, 0.80, 0.90)
FEATURES = ("position_account_gap", "composite_G", "cohort_disagreement_norm")

def choose_threshold(train, feature, target_sensitivity):
    scores, labels = [], []
    for row in train:
        scores.extend([row["event_" + feature], row["control_" + feature]])
        labels.extend([1, 0])
    best = None
    for threshold in sorted(set(scores)):
        predictions = [score > threshold for score in scores]
        positives = [i for i, label in enumerate(labels) if label == 1]
        negatives = [i for i, label in enumerate(labels) if label == 0]
        sensitivity = sum(predictions[i] for i in positives) / len(positives)
        specificity = sum(not predictions[i] for i in negatives) / len(negatives)
        if sensitivity >= target_sensitivity:
            best = (threshold, sensitivity, specificity)
    if best is None:
        raise RuntimeError("No threshold reaches target sensitivity")
    return {"threshold": best[0], "train_sensitivity": best[1],
            "train_specificity": best[2]}

def evaluate(rows, feature, threshold):
    scores, labels = [], []
    for row in rows:
        scores.extend([row["event_" + feature], row["control_" + feature]])
        labels.extend([1, 0])
    predictions = [score > threshold for score in scores]
    positives = [i for i, label in enumerate(labels) if label == 1]
    negatives = [i for i, label in enumerate(labels) if label == 0]
    sensitivity = sum(predictions[i] for i in positives) / len(positives)
    specificity = sum(not predictions[i] for i in negatives) / len(negatives)
    return {"n_pairs": len(rows), "n_dates": len(set(x["day"] for x in rows)),
            "sensitivity": sensitivity, "specificity": specificity,
            "balanced_accuracy": (sensitivity + specificity) / 2.0}

def main():
    if not SOURCE.exists():
        raise RuntimeError("Round77 artifact JSON missing: " + str(SOURCE))
    base = json.loads(SOURCE.read_text())
    pairs = base["pairs"]
    train = [x for x in pairs if x["year"] == "2024"]
    test = [x for x in pairs if x["year"] in ("2025", "2026")]
    result = {
        "round": 78,
        "question": "Does a high-sensitivity threshold produce a useful transition-risk gate on 2025-2026?",
        "design": "Thresholds chosen on 2024 matched pairs to reach target sensitivity; frozen and evaluated on 2025-2026.",
        "sample": {"train_2024_pairs": len(train), "test_2025_2026_pairs": len(test),
                   "test_dates": len(set(x["day"] for x in test))},
        "target_sensitivities": list(TARGET_SENSITIVITIES),
        "by_feature": {},
        "limitations": [
            "This reuses the Round77 matched event/control sample and is not an independent validation set.",
            "Matched-control specificity is not population-wide specificity; do not convert these figures into live alert precision.",
            "The thresholds are diagnostic operating points, not recommended production settings.",
            "Historical earliest public availability and archive-to-REST timestamp semantics remain uncertified."
        ]
    }
    for feature in FEATURES:
        result["by_feature"][feature] = {}
        for target in TARGET_SENSITIVITIES:
            fit = choose_threshold(train, feature, target)
            result["by_feature"][feature][str(target)] = {
                "fit_2024": fit,
                "test_2025_2026": evaluate(test, feature, fit["threshold"]),
                "by_year": {
                    year: evaluate([x for x in test if x["year"] == year], feature, fit["threshold"])
                    for year in ("2025", "2026")
                }
            }
    path = OUTDIR / "round78-operating-points.json"
    path.write_text(json.dumps(result, indent=2))
    print(json.dumps(result, indent=2))
    print("FULL_RESULT=" + str(path))

if __name__ == "__main__":
    main()
