import argparse
from pathlib import Path
import pandas as pd, numpy as np
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

parser = argparse.ArgumentParser(description="Strict time-purge and calibration test 11")
parser.add_argument("--price-bars", required=True, help="1m trade OHLC CSV")
parser.add_argument("--event-panel", required=True, help="H2/control daily hazard panel from test 09")
parser.add_argument("--output", default="strict_time_calibration11_predictions.csv")
args = parser.parse_args()

df = pd.read_csv(args.price_bars, usecols=["timestamp_ms", "trade_high", "trade_low", "trade_close"])
df["ts"] = pd.to_datetime(df.timestamp_ms, unit="ms", utc=True)
df = df.set_index("ts")
day = df.resample("1D", label="left", closed="left").agg({
    "trade_high": "max", "trade_low": "min", "trade_close": "last"
}).dropna()
ema = day.trade_close.ewm(span=200, adjust=False, min_periods=200).mean()
slope = ema / ema.shift(30) - 1
reg = pd.Series(np.select([
    (day.trade_close > ema) & (slope > 0),
    (day.trade_close < ema) & (slope < 0)
], ["bull", "bear"], default="transition"), index=day.index, name="regime")

r = pd.read_csv(args.event_panel, parse_dates=["timestamp"])
r["event_start"] = pd.to_datetime(r.timestamp, utc=True)
r["obs_time"] = r.event_start + pd.to_timedelta(r.day, unit="D")
r["regime"] = reg.reindex(r.obs_time.dt.floor("D")).to_numpy()
r = r.replace([np.inf, -np.inf], np.nan).dropna(subset=["dist_atr", "day", "y", "regime"])

folds = [("2025-07-01", "2025-09-29"), ("2026-01-01", "2026-03-31"), ("2026-07-01", "2026-09-29")]
models = {"pct_distance": ["dist", "day"], "atr_distance": ["dist_atr", "day"]}
print("ROWS", len(r), "EVENTS", r.event_id.nunique(), "DATE_RANGE", r.obs_time.min(), r.obs_time.max())
allpred = []
for start, end in folds:
    s, e = pd.Timestamp(start, tz="UTC"), pd.Timestamp(end, tz="UTC")
    train = r[r.event_start < s - pd.Timedelta(days=30)].copy()
    test = r[(r.event_start >= s) & (r.event_start < e)].copy()
    test = test[test.event_start + pd.Timedelta(days=30) <= r.obs_time.max() + pd.Timedelta(days=1)]
    embargo = r[(r.event_start >= s - pd.Timedelta(days=30)) & (r.event_start < s)]
    print("\nFOLD", start, "to", end, "train_events", train.event_id.nunique(),
          "test_events", test.event_id.nunique(), "embargo_events", embargo.event_id.nunique())
    if train.y.nunique() < 2 or test.y.nunique() < 2:
        print("SKIP single class")
        continue
    test["fold"] = start
    for model_name, features in models.items():
        model = LogisticRegression(C=0.1, max_iter=3000).fit(train[features], train.y)
        test[model_name + "_pred"] = model.predict_proba(test[features])[:, 1]
        pred = test[model_name + "_pred"]
        print(model_name, "AUC", roc_auc_score(test.y, pred), "Brier", brier_score_loss(test.y, pred),
              "LogLoss", log_loss(test.y, pred, labels=[0, 1]), "pred_mean", pred.mean(),
              "obs_mean", test.y.mean(), "gap", pred.mean() - test.y.mean(),
              "coef", dict(zip(features, model.coef_[0])))
        if model_name == "atr_distance":
            test["pred"] = pred
            test["pbin"] = pd.cut(pred, [0, .05, .1, .2, .3, .5, .7, 1.000001], include_lowest=True)
            print(test.groupby("pbin", observed=True).agg(
                n=("y", "size"), observed=("y", "mean"), predicted=("pred", "mean")).to_string())
    allpred.append(test)

if allpred:
    z = pd.concat(allpred, ignore_index=True)
    print("\nPOOLED OUT-OF-TIME", "rows", len(z), "events", z.event_id.nunique(),
          "event_positives", z.groupby("event_id").y.max().sum(), "rate", z.y.mean())
    for model_name in models:
        pred = z[model_name + "_pred"]
        print(model_name, "pred", pred.mean(), "AUC", roc_auc_score(z.y, pred),
              "Brier", brier_score_loss(z.y, pred), "LogLoss", log_loss(z.y, pred, labels=[0, 1]))
    rng = np.random.default_rng(20261224)
    ids = z.event_id.unique()
    groups = {event_id: z[z.event_id == event_id] for event_id in ids}
    boot = []
    for _ in range(500):
        sample = rng.choice(ids, len(ids), replace=True)
        q = pd.concat([groups[event_id] for event_id in sample], ignore_index=True)
        if q.y.nunique() < 2:
            continue
        auc_pct = roc_auc_score(q.y, q.pct_distance_pred)
        auc_atr = roc_auc_score(q.y, q.atr_distance_pred)
        boot.append((auc_pct, auc_atr, auc_atr - auc_pct,
                     brier_score_loss(q.y, q.atr_distance_pred),
                     q.atr_distance_pred.mean() - q.y.mean()))
    boot = np.asarray(boot)
    print("\nEVENT-CLUSTER BOOTSTRAP 500 valid", len(boot))
    for i, name in enumerate(["pct_auc", "atr_auc", "auc_delta", "atr_brier", "atr_calibration_gap"]):
        print(name, "median", np.median(boot[:, i]), "CI95", np.quantile(boot[:, i], [.025, .975]))
    print("\nREGIME HELDOUT")
    print(z.groupby("regime").apply(lambda x: pd.Series({
        "rows": len(x), "events": x.event_id.nunique(), "positive_rate": x.y.mean(),
        "pred_mean": x.pred.mean(), "brier": brier_score_loss(x.y, x.pred) if x.y.nunique() > 1 else np.nan,
        "auc": roc_auc_score(x.y, x.pred) if x.y.nunique() > 1 else np.nan
    }), include_groups=False).to_string())
    z["band"] = pd.cut(z.dist_atr, [-np.inf, 1, 2, 4, 8, np.inf],
                       labels=["<=1", "1-2", "2-4", "4-8", ">8"])
    print(z.groupby("band", observed=True).agg(rows=("y", "size"), positive=("y", "sum"),
          observed_rate=("y", "mean"), predicted=("pred", "mean")).to_string())
    z.to_csv(args.output, index=False)
    print("WROTE", Path(args.output).resolve())
