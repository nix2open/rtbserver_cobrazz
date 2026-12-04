from __future__ import annotations

import csv
import io
from datetime import date, datetime
from pathlib import Path
from typing import Any, Optional

from fastapi import Depends, FastAPI, HTTPException, Request, Response
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import ORJSONResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from .auth import AuthError, AuthUser, authenticate, create_session_token, parse_session_token
from .ch import get_ch
from .config import Settings, get_settings
from .meta import (
  AD_FORMAT_LABELS,
  COUNTRY_LABELS,
  DEFAULT_METRICS,
  DEVICE_TYPE_LABELS,
  DIM_UI_GROUPS,
  DIMENSIONS,
  GROUP_PRESETS,
  METRICS,
  OS_LABELS,
  SSP_LABELS,
)
from .query import (
  FilterValuesRequest,
  QueryRequest,
  TimeSeriesRequest,
  build_filter_dict_sql,
  build_filter_values_sql,
  build_query_sql,
  build_time_series_sql,
)

STATIC_DIR = Path(__file__).resolve().parents[1] / "static"

app = FastAPI(title="Inventory Planning UI", default_response_class=ORJSONResponse)
app.add_middleware(
  CORSMiddleware,
  allow_origins=["*"],
  allow_credentials=True,
  allow_methods=["*"],
  allow_headers=["*"],
)


class LoginBody(BaseModel):
  login: str = Field(min_length=1)
  password: str = Field(min_length=1)


def settings_dep() -> Settings:
  return get_settings()


def current_user(request: Request, settings: Settings = Depends(settings_dep)) -> AuthUser:
  token = request.cookies.get(settings.cookie_name)
  if not token:
    auth = request.headers.get("Authorization", "")
    if auth.lower().startswith("bearer "):
      token = auth[7:].strip()
  if not token:
    raise HTTPException(status_code=401, detail="Требуется авторизация")
  user = parse_session_token(settings, token)
  if not user:
    raise HTTPException(status_code=401, detail="Сессия истекла, войдите снова")
  return user


def _set_cookie(response: Response, settings: Settings, token: str) -> None:
  response.set_cookie(
    key=settings.cookie_name,
    value=token,
    httponly=True,
    samesite="lax",
    secure=settings.cookie_secure,
    max_age=settings.session_ttl_hours * 3600,
    path="/",
  )


@app.get("/api/v1/health")
def health(settings: Settings = Depends(settings_dep)):
  return get_ch(settings).health()


@app.post("/api/v1/auth/login")
async def login(body: LoginBody, response: Response, settings: Settings = Depends(settings_dep)):
  try:
    user = await authenticate(settings, body.login, body.password)
  except AuthError as exc:
    raise HTTPException(status_code=401, detail=str(exc)) from exc
  token = create_session_token(settings, user)
  _set_cookie(response, settings, token)
  return {
    "ok": True,
    "email": user.email,
    "user_id": user.user_id,
    "account_id": user.account_id,
    "display_name": user.display_name,
    "token": token,
    "expires_in_hours": settings.session_ttl_hours,
  }


@app.post("/api/v1/auth/logout")
def logout(response: Response, settings: Settings = Depends(settings_dep)):
  response.delete_cookie(settings.cookie_name, path="/")
  return {"ok": True}


@app.get("/api/v1/auth/me")
def me(user: AuthUser = Depends(current_user)):
  return {
    "email": user.email,
    "user_id": user.user_id,
    "account_id": user.account_id,
    "display_name": user.display_name,
  }


@app.get("/api/v1/meta")
def meta(
  response: Response,
  settings: Settings = Depends(settings_dep),
  user: AuthUser = Depends(current_user),
):
  ch = get_ch(settings)
  try:
    row = ch.date_bounds(settings.clickhouse_view)
  except Exception:
    row = {}
  response.headers["Cache-Control"] = "private, max-age=60"
  return {
    "app_name": settings.app_name,
    "timezone": settings.default_tz,
    "sample_rate": settings.sample_rate_hint,
    "min_date": _fmt_date(row.get("min_date")),
    "max_date": _fmt_date(row.get("max_date")),
    "dimension_groups": DIM_UI_GROUPS,
    "dimensions": [
      {"field": k, **{kk: vv for kk, vv in v.items()}}
      for k, v in DIMENSIONS.items()
    ],
    "metrics": [
      {"field": k, "label": v["label"], "tooltip": v["tooltip"]}
      for k, v in METRICS.items()
    ],
    "default_metrics": DEFAULT_METRICS,
    "group_presets": GROUP_PRESETS,
    "user": {
      "email": user.email,
      "display_name": user.display_name,
    },
  }


def _format_filter_label(field: str, value: str, raw_label: str) -> str:
  text = value.strip()
  label = (raw_label or "").strip()
  if field == "country":
    if text in COUNTRY_LABELS:
      return f"{text} — {COUNTRY_LABELS[text]}"
    return label or text or "(пусто)"
  if field == "inventory_type":
    return {"site": "Сайт (Site)", "app": "Приложение (App)", "unknown": "Неизвестно"}.get(
      text, label or text or "(пусто)"
    )
  if field == "user_known":
    return {"1": "Да", "0": "Нет", "true": "Да", "false": "Нет"}.get(
      text, label or text or "(пусто)"
    )
  if field == "ssp_id":
    nice = SSP_LABELS.get(text.lower(), label if label and label != text else "")
    return f"{nice} ({text})" if nice else (text or "(пусто)")
  if field == "ad_format":
    nice = AD_FORMAT_LABELS.get(text.lower(), label if label and label != text else "")
    return nice or text or "(пусто)"
  if field == "device_type":
    return DEVICE_TYPE_LABELS.get(text, label or text or "(пусто)")
  if field == "os":
    return OS_LABELS.get(text.lower(), label or text or "(пусто)")
  if label and label != text:
    return f"{label} ({text})" if text else label
  return label or text or "(пусто)"


@app.post("/api/v1/filter-values")
def filter_values(
  body: FilterValuesRequest,
  settings: Settings = Depends(settings_dep),
  user: AuthUser = Depends(current_user),
):
  ch = get_ch(settings)
  dict_table = settings.clickhouse_filter_dict
  rows: list[dict] = []
  try:
    has_dict = ch.scalar(
      "SELECT count() FROM system.tables "
      f"WHERE database = '{settings.clickhouse_database}' "
      f"AND name = '{dict_table}'"
    )
    if has_dict:
      rows, _ = ch.query(build_filter_dict_sql(body, dict_table))
  except Exception as exc:
    # Keep going to live fallback, but surface dict problems in empty cases.
    rows = []
    dict_error = str(exc)
  else:
    dict_error = ""

  if not rows:
    # Fallback: live DISTINCT over the planning view.
    try:
      sql, _, _ = build_filter_values_sql(body, settings.clickhouse_view)
      rows, _ = ch.query(sql)
    except Exception as exc:
      detail = str(exc)
      if dict_error:
        detail = f"{detail}; dict: {dict_error}"
      raise HTTPException(status_code=400, detail=f"Ошибка ClickHouse: {detail}") from exc

  out = []
  for row in rows:
    value = row.get("value")
    if value is None:
      continue
    text = str(value).strip()
    label = _format_filter_label(body.field, text, str(row.get("label") or ""))
    out.append({
      "value": text,
      "label": label,
      "bid_requests": int(row.get("bid_requests") or 0),
    })
  return out


@app.post("/api/v1/query")
def query(
  body: QueryRequest,
  settings: Settings = Depends(settings_dep),
  user: AuthUser = Depends(current_user),
):
  try:
    rows_sql, totals_sql, qmeta = build_query_sql(
      body, settings.clickhouse_view, settings.max_result_rows
    )
  except ValueError as exc:
    raise HTTPException(status_code=400, detail=str(exc)) from exc

  ch = get_ch(settings)
  try:
    rows, elapsed = ch.query(rows_sql)
    totals_rows, _ = ch.query(totals_sql)
  except Exception as exc:
    raise HTTPException(status_code=400, detail=f"Ошибка ClickHouse: {exc}") from exc
  totals = totals_rows[0] if totals_rows else {}

  low_conf = sum(1 for r in rows if int(r.get("low_confidence") or 0) == 1)
  return {
    "meta": {
      "sample_rate": settings.sample_rate_hint,
      "is_extrapolated": True,
      "sample_tier": "planning",
      "timezone": body.timezone or settings.default_tz,
      "period": qmeta["period"],
      "row_count": len(rows),
      "low_confidence_rows": low_conf,
      "elapsed_ms": elapsed,
      "warning": qmeta.get("warning"),
      "max_event_date": qmeta["period"]["end"],
    },
    "totals": _jsonable(totals),
    "rows": [_jsonable(r) for r in rows],
    "group_by": body.group_by,
    "metrics": body.metrics,
  }


@app.post("/api/v1/export.csv")
def export_csv(
  body: QueryRequest,
  settings: Settings = Depends(settings_dep),
  user: AuthUser = Depends(current_user),
):
  result = query(body, settings, user)
  columns = list(body.group_by) + list(body.metrics)
  buf = io.StringIO()
  buf.write("\ufeff")
  writer = csv.writer(buf)
  writer.writerow(columns)
  for row in result["rows"]:
    writer.writerow([row.get(c, "") for c in columns])
  data = buf.getvalue().encode("utf-8")
  filename = f"inventory_{result['meta']['period']['start']}_{result['meta']['period']['end']}.csv"
  return StreamingResponse(
    iter([data]),
    media_type="text/csv; charset=utf-8",
    headers={"Content-Disposition": f'attachment; filename="{filename}"'},
  )


@app.post("/api/v1/time_series")
def time_series(
  body: TimeSeriesRequest,
  settings: Settings = Depends(settings_dep),
  user: AuthUser = Depends(current_user),
):
  try:
    sql, start, end = build_time_series_sql(body, settings.clickhouse_view)
  except ValueError as exc:
    raise HTTPException(status_code=400, detail=str(exc)) from exc
  rows, elapsed = get_ch(settings).query(sql)
  return {
    "meta": {
      "metric": body.metric,
      "period": {"start": start.isoformat(), "end": end.isoformat()},
      "elapsed_ms": elapsed,
      "timezone": body.timezone or settings.default_tz,
    },
    "points": [
      {"day": _fmt_date(r.get("day")), "value": _num(r.get("value"))}
      for r in rows
    ],
  }


def _fmt_date(value: Any) -> Optional[str]:
  if value is None:
    return None
  if isinstance(value, (date, datetime)):
    return value.date().isoformat() if isinstance(value, datetime) else value.isoformat()
  return str(value)


def _num(value: Any) -> Any:
  if value is None:
    return None
  if isinstance(value, bool):
    return int(value)
  return value


def _jsonable(row: dict) -> dict:
  out = {}
  for k, v in row.items():
    if isinstance(v, (date, datetime)):
      out[k] = _fmt_date(v)
    elif isinstance(v, bytes):
      out[k] = v.decode("utf-8", errors="replace")
    else:
      out[k] = v
  return out


if STATIC_DIR.exists():
  app.mount("/", StaticFiles(directory=str(STATIC_DIR), html=True), name="static")
