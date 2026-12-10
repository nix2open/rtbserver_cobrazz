from __future__ import annotations

import csv
import io
from datetime import date, timedelta
from typing import Any, Literal, Optional

from fastapi import FastAPI, HTTPException, Query
from fastapi.responses import HTMLResponse, ORJSONResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from pathlib import Path

from . import control
from .ch import get_ch
from .config import get_settings
from .schemas import (
  BidPriceConfigModel,
  ConfigPutBody,
  DisableBody,
  KnobsResponse,
  knobs_catalog,
)

STATIC_DIR = Path(__file__).resolve().parents[1] / "static"

app = FastAPI(
  title="Bid price UI API",
  description=(
    "Observability + control for BidPrice on DSP FE.\n\n"
    "Runtime recommend knobs live in `bid_price.json` "
    "(`max_shade`, `max_uplift`, `min_wr_ratio`, `shade_step`, `schedule`) "
    "and are edited via **PUT /api/control/config**. "
    "Catalog: **GET /api/control/knobs**. "
    "Interactive docs: `/docs` (Swagger UI), `/redoc`."
  ),
  version="1.1.0",
  default_response_class=ORJSONResponse,
  docs_url="/docs",
  redoc_url="/redoc",
  openapi_url="/openapi.json",
)

Scope = Literal["canary", "all"]

ERROR_REASONS = (
  "deal",
  "not_first_price",
  "currency",
  "below_floor",
  "bad_price",
  "no_model",
  "inference_error",
)


def _period_bounds(period: str) -> tuple[date, date]:
  today = date.today()
  if period == "today":
    return today, today
  if period == "7d":
    return today - timedelta(days=6), today
  # default: yesterday
  y = today - timedelta(days=1)
  return y, y


def _filters_sql(
  source_id: Optional[str],
  mode: Optional[str],
) -> str:
  parts: list[str] = []
  if source_id:
    safe = source_id.replace("'", "\\'")
    parts.append(f"AND source_id = '{safe}'")
  if mode:
    safe = mode.replace("'", "\\'")
    parts.append(f"AND mode = '{safe}'")
  return " ".join(parts)


def _rim_win_sql(rim_table: str, d0: date, d1: date) -> str:
  """Paid-impression confirm: BidPriceWin alone over-marks wins."""
  return (
    f"request_id IN ("
    f"SELECT request_id FROM {rim_table} "
    f"WHERE toDate(timestamp) >= toDate('{d0}') "
    f"AND toDate(timestamp) <= toDate('{d1}')"
    f")"
  )


@app.get("/api/health")
def health() -> dict[str, Any]:
  settings = get_settings()
  ch = get_ch(settings)
  try:
    rows, ms = ch.query(
      f"SELECT count() AS c, max(event_date) AS d FROM {settings.clickhouse_table}"
    )
    row = rows[0] if rows else {"c": 0, "d": None}
    return {
      "ok": True,
      "rows": int(row.get("c") or 0),
      "max_event_date": str(row.get("d")) if row.get("d") is not None else None,
      "elapsed_ms": ms,
    }
  except Exception as exc:
    return {"ok": False, "error": str(exc)}


@app.get("/api/summary")
def summary(
  period: str = Query("yesterday", pattern="^(today|yesterday|7d)$"),
  source_id: Optional[str] = None,
  mode: Optional[str] = None,
) -> dict[str, Any]:
  settings = get_settings()
  ch = get_ch(settings)
  d0, d1 = _period_bounds(period)
  filt = _filters_sql(source_id, mode)
  table = settings.clickhouse_table
  rim = settings.clickhouse_rimpression_table
  rim_win = _rim_win_sql(rim, d0, d1)
  sql = f"""
SELECT
  countIf(bucket = 'treated') AS treated_bids,
  countIf(bucket = 'holdout') AS holdout_bids,
  countIf(bucket = 'treated' AND sent_price != original_price) AS treated_changed,
  sumIf(original_price - sent_price,
        bucket = 'treated' AND {rim_win} AND sent_price < original_price) AS saved,
  sumIf(sent_price - original_price,
        bucket = 'treated' AND {rim_win} AND sent_price > original_price) AS overspend,
  sumIf(pub_payout_price - original_price,
        bucket = 'treated' AND {rim_win}
        AND pub_payout_price > 0 AND original_price < pub_payout_price) AS coef_saved,
  sumIf(original_price - pub_payout_price,
        bucket = 'treated' AND {rim_win}
        AND pub_payout_price > 0 AND original_price > pub_payout_price) AS coef_overspend,
  countIf(bucket = 'treated' AND {rim_win} AND pub_payout_price > 0) AS coef_stage_wins,
  avgIf(pub_payout_price,
        bucket = 'treated' AND {rim_win} AND pub_payout_price > 0) AS avg_pub_payout,
  avgIf(original_price,
        bucket = 'treated' AND {rim_win} AND pub_payout_price > 0) AS avg_after_coef,
  avgIf(sent_price,
        bucket = 'treated' AND {rim_win} AND pub_payout_price > 0) AS avg_sent,
  countIf(bucket = 'treated' AND {rim_win}) AS treated_wins,
  countIf(bucket = 'holdout' AND {rim_win}) AS holdout_wins,
  countIf(won = -1) AS won_pending,
  countIf(reason IN {ERROR_REASONS}) AS errors
FROM {table}
WHERE event_date >= toDate('{d0}') AND event_date <= toDate('{d1}')
  {filt}
"""
  try:
    rows, ms = ch.query(sql)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc
  row = rows[0] if rows else {}
  treated = int(row.get("treated_bids") or 0)
  holdout = int(row.get("holdout_bids") or 0)
  if treated == 0 and holdout == 0:
    return {
      "period": period,
      "from": str(d0),
      "to": str(d1),
      "empty": True,
      "message": "нет данных",
      "elapsed_ms": ms,
      "cards": {},
    }
  pending = int(row.get("won_pending") or 0)
  # Prices in the log are OpenRTB CPM. One win ≈ one impression → ₽ = ΔCPM / 1000.
  # Stages: pub_payout → after_coef (original) → BidPrice (sent). BidCost off.
  saved_cpm = float(row.get("saved") or 0)
  overspend_cpm = float(row.get("overspend") or 0)
  coef_saved_cpm = float(row.get("coef_saved") or 0)
  coef_over_cpm = float(row.get("coef_overspend") or 0)
  coef_wins = int(row.get("coef_stage_wins") or 0)
  cards = {
    "treated_bids": treated,
    "holdout_bids": holdout,
    "treated_changed": int(row.get("treated_changed") or 0),
    "saved_cpm": saved_cpm,
    "overspend_cpm": overspend_cpm,
    "saved": saved_cpm / 1000.0,
    "overspend": overspend_cpm / 1000.0,
    "coef_saved_cpm": coef_saved_cpm,
    "coef_overspend_cpm": coef_over_cpm,
    "coef_saved": coef_saved_cpm / 1000.0,
    "coef_overspend": coef_over_cpm / 1000.0,
    "avg_pub_payout": float(row.get("avg_pub_payout") or 0),
    "avg_after_coef": float(row.get("avg_after_coef") or 0),
    "avg_sent": float(row.get("avg_sent") or 0),
    "currency": "RUB",
    "money_note": (
      "₽ = Σ(ΔCPM)/1000 по победам, подтверждённым RImpression "
      "(не BidPriceWin/nurl)"
    ),
    "win_rate_treated": (
      float(row.get("treated_wins") or 0) / treated if treated else 0.0
    ),
    "win_rate_holdout": (
      float(row.get("holdout_wins") or 0) / holdout if holdout else 0.0
    ),
    "errors": int(row.get("errors") or 0),
    "won_pending": pending,
    "saved_note": (
      "ещё нет сверки с показами" if pending == treated + holdout and pending > 0
      else None
    ),
    "coef_note": (
      None if coef_wins > 0
      else "нет pub_payout_price (нужен релиз CM+FE с 3 этапами)"
    ),
  }
  return {
    "period": period,
    "from": str(d0),
    "to": str(d1),
    "empty": False,
    "elapsed_ms": ms,
    "cards": cards,
  }


@app.get("/api/by_source")
def by_source(
  period: str = Query("yesterday", pattern="^(today|yesterday|7d)$"),
  source_id: Optional[str] = None,
  mode: Optional[str] = None,
) -> dict[str, Any]:
  settings = get_settings()
  ch = get_ch(settings)
  d0, d1 = _period_bounds(period)
  filt = _filters_sql(source_id, mode)
  table = settings.clickhouse_table
  rim = settings.clickhouse_rimpression_table
  rim_win = _rim_win_sql(rim, d0, d1)
  sql = f"""
SELECT
  source_id,
  any(mode) AS mode,
  any(percent) AS percent,
  countIf(bucket = 'treated') AS treated_bids,
  countIf(bucket = 'holdout') AS holdout_bids,
  countIf(bucket = 'treated' AND sent_price != original_price) AS treated_changed,
  sumIf(original_price - sent_price,
        bucket = 'treated' AND {rim_win} AND sent_price < original_price) AS saved,
  sumIf(sent_price - original_price,
        bucket = 'treated' AND {rim_win} AND sent_price > original_price) AS overspend,
  if(countIf(bucket = 'treated') = 0, 0,
     countIf(bucket = 'treated' AND {rim_win}) / countIf(bucket = 'treated'))
    AS win_rate_treated,
  if(countIf(bucket = 'holdout') = 0, 0,
     countIf(bucket = 'holdout' AND {rim_win}) / countIf(bucket = 'holdout'))
    AS win_rate_holdout,
  countIf(reason IN {ERROR_REASONS}) AS errors
FROM {table}
WHERE event_date >= toDate('{d0}') AND event_date <= toDate('{d1}')
  {filt}
GROUP BY source_id
ORDER BY treated_bids DESC
LIMIT 500
"""
  try:
    rows, ms = ch.query(sql)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc
  if not rows:
    return {
      "period": period,
      "empty": True,
      "message": "нет данных",
      "rows": [],
      "elapsed_ms": ms,
    }
  for row in rows:
    saved_cpm = float(row.get("saved") or 0)
    overspend_cpm = float(row.get("overspend") or 0)
    row["saved_cpm"] = saved_cpm
    row["overspend_cpm"] = overspend_cpm
    row["saved"] = saved_cpm / 1000.0
    row["overspend"] = overspend_cpm / 1000.0
  return {"period": period, "empty": False, "rows": rows, "elapsed_ms": ms}


@app.get("/api/errors")
def errors(
  period: str = Query("yesterday", pattern="^(today|yesterday|7d)$"),
  source_id: Optional[str] = None,
  mode: Optional[str] = None,
) -> dict[str, Any]:
  settings = get_settings()
  ch = get_ch(settings)
  d0, d1 = _period_bounds(period)
  filt = _filters_sql(source_id, mode)
  table = settings.clickhouse_table
  sql = f"""
SELECT reason, count() AS cnt
FROM {table}
WHERE event_date >= toDate('{d0}') AND event_date <= toDate('{d1}')
  AND reason IN {ERROR_REASONS}
  {filt}
GROUP BY reason
ORDER BY cnt DESC
"""
  try:
    rows, ms = ch.query(sql)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc
  return {"period": period, "rows": rows, "elapsed_ms": ms}


@app.get("/api/by_source.csv")
def by_source_csv(
  period: str = Query("yesterday", pattern="^(today|yesterday|7d)$"),
  source_id: Optional[str] = None,
  mode: Optional[str] = None,
):
  data = by_source(period=period, source_id=source_id, mode=mode)
  buf = io.StringIO()
  fields = [
    "source_id",
    "mode",
    "percent",
    "treated_bids",
    "holdout_bids",
    "treated_changed",
    "saved",
    "overspend",
    "saved_cpm",
    "overspend_cpm",
    "win_rate_treated",
    "win_rate_holdout",
    "errors",
  ]
  writer = csv.DictWriter(buf, fieldnames=fields, extrasaction="ignore")
  writer.writeheader()
  for row in data.get("rows") or []:
    writer.writerow(row)
  buf.seek(0)
  return StreamingResponse(
    iter([buf.getvalue()]),
    media_type="text/csv",
    headers={"Content-Disposition": "attachment; filename=bid_price_by_source.csv"},
  )


@app.on_event("startup")
def _startup_seed() -> None:
  try:
    control.seed_local_from_canary(get_settings())
  except Exception:
    pass


@app.get(
  "/api/control/knobs",
  response_model=KnobsResponse,
  tags=["control"],
  summary="Catalog of tunable bid_price.json knobs",
)
def control_knobs() -> KnobsResponse:
  return knobs_catalog()


@app.get("/api/control/status", tags=["control"])
def control_status(
  scope: Scope = Query("all"),
  probe: bool = Query(True),
) -> dict[str, Any]:
  settings = get_settings()
  if not probe:
    return {
      "local": {
        "config": control.read_local_config(settings),
        "disabled": control.read_local_disabled(settings),
        "config_path": settings.config_local_path,
        "disable_path": settings.disable_local_path,
      },
      "canary": settings.fe_canary,
      "scope": scope,
      "hosts": [],
      "summary": {"total": 0, "ok": 0, "failed": 0, "disabled": 0, "enabled": 0},
    }
  try:
    return control.status(settings, scope=scope)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc


@app.get(
  "/api/control/config",
  tags=["control"],
  summary="Read local mirror of bid_price.json + kill-switch",
)
def get_control_config() -> dict[str, Any]:
  settings = get_settings()
  return {
    "config": control.read_local_config(settings),
    "disabled": control.read_local_disabled(settings),
    "allowed_modes": list(control.ALLOWED_MODES),
    "knobs": knobs_catalog().model_dump(),
    "canary": settings.fe_canary,
  }


@app.put(
  "/api/control/config",
  tags=["control"],
  summary="Validate, save, and fan-out bid_price.json",
)
def put_control_config(body: ConfigPutBody) -> dict[str, Any]:
  settings = get_settings()
  try:
    cfg = control.validate_config(body.config.model_dump(mode="python"))
  except ValueError as exc:
    raise HTTPException(status_code=400, detail=str(exc)) from exc
  try:
    return control.apply_config(settings, cfg, body.scope)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc


@app.post(
  "/api/control/disable",
  tags=["control"],
  summary="Fan-out bid_price kill-switch on FE",
)
def post_control_disable(body: DisableBody) -> dict[str, Any]:
  settings = get_settings()
  try:
    return control.apply_disable(settings, body.disabled, body.scope)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc


@app.get(
  "/api/control/config/schema",
  tags=["control"],
  summary="JSON Schema for bid_price.json body",
)
def control_config_schema() -> dict[str, Any]:
  return BidPriceConfigModel.model_json_schema()


@app.get(
  "/api/control/known_sources",
  tags=["control"],
  summary="Sources from bid logs vs config coverage",
)
def known_sources(
  days: int = Query(7, ge=1, le=60),
) -> dict[str, Any]:
  settings = get_settings()
  ch = get_ch(settings)
  table = settings.clickhouse_table
  sql = f"""
SELECT source_id, count() AS bids
FROM {table}
WHERE event_date >= today() - {int(days)}
GROUP BY source_id
ORDER BY bids DESC
LIMIT 200
"""
  try:
    rows, ms = ch.query(sql)
  except Exception as exc:
    raise HTTPException(status_code=502, detail=str(exc)) from exc
  cfg = control.read_local_config(settings)
  sources_cfg = cfg.get("sources") or {}
  configured = sorted(sources_cfg.keys())
  configured_set = set(configured)
  default_mode = cfg.get("default_mode", "off")
  default_percent = int(cfg.get("default_percent", 0) or 0)
  via_default: list[dict[str, Any]] = []
  overrides: list[dict[str, Any]] = []
  for row in rows:
    sid = str(row.get("source_id") or "")
    if not sid:
      continue
    bids = int(row.get("bids") or 0)
    if sid in configured_set:
      block = sources_cfg.get(sid) or {}
      overrides.append({
        "source_id": sid,
        "bids": bids,
        "mode": block.get("mode", "off"),
        "percent": int(block.get("percent", 0) or 0),
      })
    else:
      via_default.append({
        "source_id": sid,
        "bids": bids,
        "mode": default_mode,
        "percent": default_percent,
      })
  return {
    "days": days,
    "from_events": rows,
    "configured": configured,
    "default_mode": default_mode,
    "default_percent": default_percent,
    "via_default": via_default,
    "overrides": overrides,
    "elapsed_ms": ms,
  }


@app.get("/", response_class=HTMLResponse)
def index() -> HTMLResponse:
  index_path = STATIC_DIR / "index.html"
  if not index_path.exists():
    return HTMLResponse("<h1>bid-price-ui</h1><p>static/index.html missing</p>")
  return HTMLResponse(index_path.read_text(encoding="utf-8"))


if STATIC_DIR.exists():
  app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")


def run() -> None:
  import uvicorn

  settings = get_settings()
  uvicorn.run(
    "app.main:app",
    host=settings.bind_host,
    port=settings.bind_port,
    reload=False,
  )


if __name__ == "__main__":
  run()
