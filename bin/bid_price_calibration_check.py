#!/usr/bin/env python3
"""Offline: predicted vs empirical ΔWR by shade bin for a source (default btw).

Compares model.recommend shade depth under several min_wr_ratio values and
empirical win-rate by relative shade bins from bid_price_events.
"""

from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
from collections import defaultdict
from typing import Dict, List, Tuple

# Reuse train helpers without installing a package.
sys.path.insert(0, str(__file__).rsplit("/", 1)[0])
from bid_price_train import (  # type: ignore  # noqa: E402
  eval_params,
  p_win,
  recommend,
)


def run_ch(host: str, sql: str) -> str:
  cmd = ["clickhouse-client", "--host", host, "--format", "TSV", "-q", sql]
  try:
    return subprocess.check_output(cmd, text=True)
  except FileNotFoundError:
    remote_sql = sql.replace("'", "'\\''")
    cmd = [
      "ssh", "-i", "/Users/n.fedorenko/kk1", "-o", "IdentitiesOnly=yes",
      "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=no",
      f"nikolay_fedorenko@{host}",
      f"clickhouse-client --format TSV -q '{remote_sql}'",
    ]
    return subprocess.check_output(cmd, text=True)


def load_model(path: str) -> Dict:
  with open(path, encoding="utf-8") as f:
    return json.load(f)


def fetch_btw_rows(host: str, days: int, grace_min: int, source: str):
  sql = f"""
SELECT
  original_price,
  sent_price,
  won,
  if(original_price > 0, (original_price - sent_price) / original_price, 0) AS rel_shade
FROM default.bid_price_events
WHERE source_id = '{source}'
  AND event_time >= now() - INTERVAL {days} DAY
  AND event_time < now() - INTERVAL {grace_min} MINUTE
  AND at = 1
  AND won IN (0, 1)
  AND original_price > 0
  AND sent_price > 0
"""
  text = run_ch(host, sql.strip())
  rows = []
  for line in text.splitlines():
    if not line.strip():
      continue
    parts = line.split("\t")
    if len(parts) < 4:
      continue
    rows.append(
      (float(parts[0]), float(parts[1]), int(parts[2]), float(parts[3]))
    )
  return rows


def empirical_by_shade(
  rows: List[Tuple[float, float, int, float]],
) -> List[Tuple[str, int, float]]:
  bins = defaultdict(lambda: [0, 0])  # n, wins
  for _orig, _sent, won, rel in rows:
    if rel < 0.025:
      key = "0.00"
    else:
      # 0.05 bins centered like recommend grid
      b = round(rel / 0.05) * 0.05
      key = f"{b:.2f}"
    bins[key][0] += 1
    bins[key][1] += won
  out = []
  for key in sorted(bins.keys(), key=float):
    n, w = bins[key]
    out.append((key, n, w / n if n else 0.0))
  return out


def main() -> int:
  ap = argparse.ArgumentParser(description=__doc__)
  ap.add_argument("--clickhouse-host", default="click00")
  ap.add_argument("--source", default="btw")
  ap.add_argument("--days", type=int, default=2)
  ap.add_argument("--grace-min", type=int, default=180)
  ap.add_argument("--max-shade", type=float, default=0.50)
  ap.add_argument("--shade-step", type=float, default=0.05)
  ap.add_argument(
    "--min-wr-ratios", default="0.85,0.80,0.75",
    help="comma-separated min_wr_ratio values to eval",
  )
  ap.add_argument(
    "--model",
    default="",
    help="path to bid_price_model.bin JSON; if empty, skip predicted curves",
  )
  args = ap.parse_args()

  rows = fetch_btw_rows(
    args.clickhouse_host, args.days, args.grace_min, args.source)
  if len(rows) < 100:
    print(f"FAIL: rows={len(rows)} too few", file=sys.stderr)
    return 2

  print(f"source={args.source} rows={len(rows)} days={args.days}")
  print("empirical WR by relative shade bin:")
  base_wr = None
  for key, n, wr in empirical_by_shade(rows):
    if key == "0.00":
      base_wr = wr
    ratio = (wr / base_wr) if base_wr and base_wr > 0 else float("nan")
    print(f"  shade={key} n={n} wr={wr:.4f} vs0={ratio:.3f}")

  if not args.model:
    print("no --model; skip predicted shade curves")
    return 0

  model = load_model(args.model)
  params = model.get("sources", {}).get(args.source) or model.get("global")
  if not params:
    print("FAIL: no params in model", file=sys.stderr)
    return 2

  samples = [(sent, orig, won) for orig, sent, won, _ in rows]
  ratios = [float(x) for x in args.min_wr_ratios.split(",") if x.strip()]
  print("predicted recommend under max_shade="
        f"{args.max_shade} and min_wr_ratio grid:")
  for r in ratios:
    m = eval_params(
      params, samples, args.max_shade, r, args.shade_step)
    print(
      f"  min_wr_ratio={r:.2f} shade_share={m['shade_share']:.3f} "
      f"mean_rel_shade={m['mean_rel_shade']:.3f} auc={m['auc']:.3f}"
    )
    # Spot-check a few originals
    for orig in (1.0, 5.0, 10.0, 20.0):
      rec = recommend(
        params, orig, 0.0, args.max_shade, r, args.shade_step)
      print(f"    orig={orig:.1f} rec={rec:.3f} "
            f"shade={(orig - rec) / orig if orig else 0:.3f} "
            f"p_base={p_win(params, orig, orig):.3f} "
            f"p_rec={p_win(params, rec, orig):.3f}")
  return 0


if __name__ == "__main__":
  raise SystemExit(main())
