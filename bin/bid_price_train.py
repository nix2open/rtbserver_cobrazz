#!/usr/bin/env python3
"""Train BidPrice v1 price_logit + quality metrics (CH + Influx/Grafana).

Shadow use: install model while bid_price.json keeps mode=shadow → FE logs
model_price but does not change seatbid.bid.price.

Because first-price notices usually have win_price≈sent, price sensitivity is
estimated from win-rate vs original_price bins within each source (proxy
elasticity), then applied as:
  logit P(win|price) = logit(W0) + beta * log(price/original)
where W0 is the source baseline win rate on the train slice.

Gates: holdout AUC >= --min-auc (default 0.55), unless --force.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import subprocess
import sys
import time
from collections import defaultdict
from datetime import datetime, timezone
from typing import Dict, List, Sequence, Tuple

Sample = Tuple[float, float, int]  # price, original, won
Row = Tuple[str, float, float, int, int]  # source, orig, sent, won, ts

QUERY = """
SELECT
  source_id,
  original_price,
  sent_price,
  won,
  toUnixTimestamp(event_time) AS ts
FROM default.bid_price_events
WHERE event_time >= now() - INTERVAL {days} DAY
  AND event_time < now() - INTERVAL {grace_min} MINUTE
  AND at = 1
  AND won IN (0, 1)
  AND original_price > 0
  AND sent_price > 0
FORMAT TSV
"""


def run_ch(host: str, sql: str) -> str:
  if host in ("localhost", "127.0.0.1", ""):
    cmd = ["clickhouse-client", "--query", sql]
  else:
    cmd = [
      "ssh", "-i", os.path.expanduser("~/kk1"),
      "-o", "IdentitiesOnly=yes", "-o", "BatchMode=yes",
      f"nikolay_fedorenko@{host}",
      "clickhouse-client", "--query", sql,
    ]
  proc = subprocess.run(cmd, check=True, capture_output=True, text=True)
  return proc.stdout


def fetch_rows(host: str, days: int, grace_min: int = 15) -> List[Row]:
  out = run_ch(
    host,
    QUERY.format(days=int(days), grace_min=int(grace_min)),
  )
  rows: List[Row] = []
  for line in out.splitlines():
    if not line.strip():
      continue
    p = line.split("\t")
    if len(p) < 5:
      continue
    rows.append((p[0], float(p[1]), float(p[2]), int(p[3]), int(p[4])))
  return rows


def logit(p: float) -> float:
  p = min(1.0 - 1e-6, max(1e-6, p))
  return math.log(p / (1.0 - p))


def sigmoid(z: float) -> float:
  z = max(-30.0, min(30.0, z))
  return 1.0 / (1.0 + math.exp(-z))


def fit_price_logit(samples: Sequence[Sample]) -> Dict[str, float]:
  """Fit logit(P) = a + b*log(price) from win-rate bins by original/sent price.

  Uses observational price level as a proxy for bid price. Shading then moves
  along the same curve: lower price → usually lower P when b>0.
  """
  if not samples:
    return {"intercept": logit(0.05), "log_price": 1.0, "log_original": 0.0}
  bins: Dict[int, List[int]] = defaultdict(list)
  for price, original, y in samples:
    # Prefer the price that would be scored at inference (sent≈original today).
    px = price if price > 0 else original
    b = int(math.floor(math.log(max(px, 1e-6)) * 4.0))
    bins[b].append(y)
  xs: List[float] = []
  ys: List[float] = []
  ws: List[float] = []
  for b, ys_b in bins.items():
    if len(ys_b) < 60:
      continue
    wr = sum(ys_b) / len(ys_b)
    logp = (b + 0.5) / 4.0
    xs.append(logp)
    ys.append(logit(wr))
    ws.append(float(len(ys_b)))
  if len(xs) < 3:
    base_wr = sum(y for _, _, y in samples) / max(len(samples), 1)
    return {
      "intercept": logit(max(base_wr, 0.01)),
      "log_price": 1.0,
      "log_original": 0.0,
    }
  sw = sum(ws)
  mx = sum(w * x for w, x in zip(ws, xs)) / sw
  my = sum(w * y for w, y in zip(ws, ys)) / sw
  num = sum(w * (x - mx) * (y - my) for w, x, y in zip(ws, xs, ys))
  den = sum(w * (x - mx) ** 2 for w, x in zip(ws, xs))
  beta = num / den if den > 1e-9 else 1.0
  # Expect non-negative slope; if negative, fall back to mild prior.
  if beta < 0.2:
    beta = 1.0
  beta = min(beta, 5.0)
  intercept = my - beta * mx
  return {
    "intercept": intercept,
    "log_price": beta,
    "log_original": 0.0,
  }


def p_win(params: Dict[str, float], price: float, original: float) -> float:
  z = (
    params["intercept"]
    + params["log_price"] * math.log(max(price, 1e-9))
    + params["log_original"] * math.log(max(original, 1e-9))
  )
  return sigmoid(z)


def recommend(
  params: Dict[str, float],
  original: float,
  bidfloor: float,
  max_shade: float,
  min_wr_ratio: float = 0.85,
  shade_step: float = 0.05,
) -> float:
  best = original
  best_score = -1e300
  u = -max_shade
  base_p = p_win(params, original, original)
  wr_floor = base_p * min(1.0, max(0.0, min_wr_ratio))
  step = shade_step if 0.0 < shade_step <= 1.0 else 0.05
  while u <= 1e-12:
    price = original * (1.0 + u)
    if price >= max(bidfloor, 1e-9):
      pw = p_win(params, price, original)
      # Keep proposals that do not crush win rate too hard vs baseline.
      if pw >= wr_floor:
        score = pw * (original - price)
        if score > best_score:
          best_score = score
          best = price
    u += step
  return best


def auc_score(pairs: List[Tuple[float, int]]) -> float:
  pos = [s for s, y in pairs if y == 1]
  neg = [s for s, y in pairs if y == 0]
  if not pos or not neg:
    return float("nan")
  ranked = sorted(pairs, key=lambda t: t[0])
  n = len(ranked)
  sum_pos_rank = 0.0
  i = 0
  while i < n:
    j = i
    while j < n and ranked[j][0] == ranked[i][0]:
      j += 1
    avg_rank = (i + j + 1) / 2.0
    for k in range(i, j):
      if ranked[k][1] == 1:
        sum_pos_rank += avg_rank
    i = j
  return (sum_pos_rank - len(pos) * (len(pos) + 1) / 2.0) / (
    len(pos) * len(neg)
  )


def eval_params(
  params: Dict[str, float],
  samples: Sequence[Sample],
  max_shade: float,
  min_wr_ratio: float = 0.85,
  shade_step: float = 0.05,
) -> Dict[str, float]:
  pairs: List[Tuple[float, int]] = []
  ll = 0.0
  brier = 0.0
  shade_n = 0
  rel_shade = 0.0
  for price, original, y in samples:
    p = min(1.0 - 1e-12, max(1e-12, p_win(params, price, original)))
    ll += -(y * math.log(p) + (1 - y) * math.log(1.0 - p))
    brier += (p - y) ** 2
    pairs.append((p, y))
    rec = recommend(
      params, original, 0.0, max_shade, min_wr_ratio, shade_step)
    if rec + 1e-9 < original:
      shade_n += 1
      rel_shade += (original - rec) / original
  n = max(len(samples), 1)
  pos = sum(y for _, _, y in samples)
  return {
    "rows": float(len(samples)),
    "positives": float(pos),
    "auc": auc_score(pairs),
    "logloss": ll / n,
    "brier": brier / n,
    "pos_rate": pos / n,
    "shade_share": shade_n / n,
    "mean_rel_shade": (rel_shade / shade_n) if shade_n else 0.0,
  }


def time_split(
  rows: List[Row], holdout_frac: float
) -> Tuple[List[Row], List[Row]]:
  ordered = sorted(rows, key=lambda r: r[4])
  cut = int(len(ordered) * (1.0 - holdout_frac))
  cut = max(1, min(len(ordered) - 1, cut))
  return ordered[:cut], ordered[cut:]


def to_samples(rows: Sequence[Row]) -> List[Sample]:
  return [(sent, orig, won) for _, orig, sent, won, _ in rows]


def ensure_metrics_table(host: str) -> None:
  run_ch(
    host,
    "CREATE TABLE IF NOT EXISTS default.bid_price_model_metrics ("
    "event_time DateTime, "
    "model_version String, "
    "source_id String, "
    "rows UInt64, "
    "positives UInt64, "
    "auc Float64, "
    "logloss Float64, "
    "brier Float64, "
    "pos_rate Float64, "
    "shade_share Float64, "
    "mean_rel_shade Float64, "
    "gate_ok UInt8, "
    "installed UInt8, "
    "details String"
    ") ENGINE = MergeTree ORDER BY (event_time, source_id) "
    "TTL toDate(event_time) + INTERVAL 180 DAY DELETE",
  )


def insert_metrics(host: str, values_sql: str) -> None:
  cols = (
    "event_time, model_version, source_id, rows, positives, auc, logloss, "
    "brier, pos_rate, shade_share, mean_rel_shade, gate_ok, installed, details"
  )
  run_ch(
    host,
    f"INSERT INTO default.bid_price_model_metrics ({cols}) VALUES {values_sql}",
  )


def write_influx(url: str, db: str, lines: List[str]) -> None:
  if not url or not lines:
    return
  body = "\n".join(lines) + "\n"
  cmd = [
    "curl", "-sS", "--max-time", "5",
    "-o", "/dev/null", "-w", "%{http_code}",
    "-XPOST", f"{url}/write?db={db}",
    "--data-binary", body,
  ]
  proc = subprocess.run(cmd, check=False, capture_output=True, text=True)
  code = proc.stdout.strip()
  if code not in ("204", "200"):
    print(f"WARN influx http={code} err={proc.stderr.strip()}", file=sys.stderr)
  else:
    print(f"OK influx points={len(lines)} http={code}")


def main() -> int:
  ap = argparse.ArgumentParser(description=__doc__)
  ap.add_argument("--clickhouse-host", default="click00")
  ap.add_argument("--days", type=int, default=14)
  ap.add_argument("--holdout-frac", type=float, default=0.2)
  ap.add_argument("--max-shade", type=float, default=0.30)
  ap.add_argument("--min-wr-ratio", type=float, default=0.85,
    help="reject shades with P(win) < ratio * P(win|original)")
  ap.add_argument("--shade-step", type=float, default=0.05,
    help="recommend grid step relative to original")
  ap.add_argument("--min-rows", type=int, default=5000)
  ap.add_argument("--min-source-rows", type=int, default=400)
  ap.add_argument("--min-auc", type=float, default=0.55)
  ap.add_argument("--force", action="store_true")
  ap.add_argument("--out", default="bid_price_model.bin")
  ap.add_argument("--metrics-json", default="")
  ap.add_argument("--influx-url", default="http://192.168.10.144:8086")
  ap.add_argument("--influx-db", default="telegraf")
  ap.add_argument("--skip-influx", action="store_true")
  ap.add_argument("--skip-ch-metrics", action="store_true")
  ap.add_argument("--model-version", default="")
  ap.add_argument("--grace-min", type=int, default=15,
    help="drop newest N minutes (wins arrive before loss labels)")
  args = ap.parse_args()

  rows = fetch_rows(args.clickhouse_host, args.days, args.grace_min)
  if len(rows) < args.min_rows:
    print(f"FAIL: rows={len(rows)} < min_rows={args.min_rows}", file=sys.stderr)
    return 2

  train_rows, hold_rows = time_split(rows, args.holdout_frac)
  train_s = to_samples(train_rows)
  hold_s = to_samples(hold_rows)

  global_params = fit_price_logit(train_s)

  by_src_train: Dict[str, List[Sample]] = defaultdict(list)
  by_src_hold: Dict[str, List[Sample]] = defaultdict(list)
  for src, orig, sent, won, _ts in train_rows:
    by_src_train[src].append((sent, orig, won))
  for src, orig, sent, won, _ts in hold_rows:
    by_src_hold[src].append((sent, orig, won))

  sources: Dict[str, Dict[str, float]] = {}
  for src, samples in by_src_train.items():
    if len(samples) < args.min_source_rows:
      continue
    sources[src] = fit_price_logit(samples)

  version = args.model_version or datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
  global_hold = eval_params(
    global_params, hold_s, args.max_shade, args.min_wr_ratio, args.shade_step)
  gate_ok = (
    math.isfinite(global_hold["auc"])
    and global_hold["auc"] >= args.min_auc
    and math.isfinite(global_hold["logloss"])
  )
  install = gate_ok or args.force

  per_source_metrics = {}
  for src, params in sources.items():
    hs = by_src_hold.get(src) or []
    if len(hs) < 50:
      continue
    per_source_metrics[src] = eval_params(
      params, hs, args.max_shade, args.min_wr_ratio, args.shade_step)

  model = {
    "version": 1,
    "type": "price_logit",
    "model_version": version,
    "global": global_params,
    "sources": sources,
    "meta": {
      "trained_at": version,
      "method": "price_bin_logit",
      "days": args.days,
      "train_rows": len(train_s),
      "holdout_rows": len(hold_s),
      "global_beta": global_params.get("log_price"),
      "sources_fitted": sorted(sources.keys()),
      "holdout": global_hold,
      "gate_ok": gate_ok,
      "installed": install,
    },
  }

  if install:
    with open(args.out, "w", encoding="utf-8") as f:
      json.dump(model, f, indent=2)
      f.write("\n")
    print(f"OK model {args.out} version={version} gate_ok={int(gate_ok)}")
  else:
    print(
      f"SKIP install: auc={global_hold['auc']:.4f} < min_auc={args.min_auc}",
      file=sys.stderr,
    )

  report = {
    "model_version": version,
    "gate_ok": gate_ok,
    "installed": install,
    "global_holdout": global_hold,
    "global_beta": global_params.get("log_price"),
    "global_params": global_params,
    "sources": per_source_metrics,
  }
  if args.metrics_json:
    with open(args.metrics_json, "w", encoding="utf-8") as f:
      json.dump(report, f, indent=2)
      f.write("\n")

  now = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M:%S")

  def esc(s: str) -> str:
    return s.replace("\\", "\\\\").replace("'", "\\'")

  ch_values = []

  def add_metric(source_id: str, m: Dict[str, float], details: str) -> None:
    auc = float(m["auc"]) if math.isfinite(m["auc"]) else 0.0
    ch_values.append(
      f"('{now}','{esc(version)}','{esc(source_id)}',"
      f"{int(m['rows'])},{int(m['positives'])},{auc},"
      f"{float(m['logloss'])},{float(m['brier'])},{float(m['pos_rate'])},"
      f"{float(m['shade_share'])},{float(m['mean_rel_shade'])},"
      f"{1 if gate_ok else 0},{1 if install else 0},'{esc(details[:400])}')"
    )

  add_metric("", global_hold, "global_holdout")
  for src, m in per_source_metrics.items():
    add_metric(src, m, "source_holdout")

  if not args.skip_ch_metrics:
    try:
      ensure_metrics_table(args.clickhouse_host)
      insert_metrics(args.clickhouse_host, ",".join(ch_values))
      print("OK ch metrics inserted")
    except Exception as ex:  # noqa: BLE001
      print(f"WARN ch metrics: {ex}", file=sys.stderr)

  if not args.skip_influx:
    ts_ns = int(time.time() * 1e9)
    lines = [
      "bid_price_model,scope=global,stage=holdout "
      f"auc={global_hold['auc']},logloss={global_hold['logloss']},"
      f"brier={global_hold['brier']},pos_rate={global_hold['pos_rate']},"
      f"shade_share={global_hold['shade_share']},"
      f"mean_rel_shade={global_hold['mean_rel_shade']},"
      f"beta={global_params.get('log_price', 0.0)},rows={int(global_hold['rows'])}i,"
      f"gate_ok={1 if gate_ok else 0}i,installed={1 if install else 0}i {ts_ns}"
    ]
    for src, m in per_source_metrics.items():
      safe = src.replace(" ", "\\ ").replace(",", "\\,")
      lines.append(
        f"bid_price_model,scope=source,source={safe},stage=holdout "
        f"auc={m['auc']},logloss={m['logloss']},brier={m['brier']},"
        f"pos_rate={m['pos_rate']},shade_share={m['shade_share']},"
        f"mean_rel_shade={m['mean_rel_shade']},rows={int(m['rows'])}i {ts_ns}"
      )
    write_influx(args.influx_url, args.influx_db, lines)

  print(
    f"holdout auc={global_hold['auc']:.4f} logloss={global_hold['logloss']:.4f} "
    f"shade_share={global_hold['shade_share']:.3f} "
    f"beta={global_params.get('log_price', 0.0):.3f} "
    f"pos_rate={global_hold['pos_rate']:.4f}"
  )
  return 0 if install else 4


if __name__ == "__main__":
  raise SystemExit(main())
