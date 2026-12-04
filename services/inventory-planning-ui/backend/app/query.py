from __future__ import annotations

from datetime import date, datetime, timedelta
from typing import Any, Optional
from zoneinfo import ZoneInfo

from pydantic import BaseModel, Field, field_validator, model_validator

from .meta import (
  DEFAULT_METRICS,
  FILTER_FIELDS,
  GROUP_FIELDS,
  HIGH_CARDINALITY,
  METRICS,
)


class Period(BaseModel):
  preset: str = "yesterday"
  start: Optional[date] = None
  end: Optional[date] = None


class FilterClause(BaseModel):
  field: str
  op: str = "in"
  values: list[Any] = Field(default_factory=list)

  @field_validator("field")
  @classmethod
  def field_ok(cls, v: str) -> str:
    if v not in FILTER_FIELDS:
      raise ValueError(f"Недопустимое поле фильтра: {v}")
    return v


class OrderBy(BaseModel):
  field: str
  dir: str = "desc"

  @field_validator("dir")
  @classmethod
  def dir_ok(cls, v: str) -> str:
    v = v.lower()
    if v not in ("asc", "desc"):
      raise ValueError("dir must be asc|desc")
    return v


class QueryRequest(BaseModel):
  period: Period = Field(default_factory=Period)
  timezone: str = "Europe/Moscow"
  filters: list[FilterClause] = Field(default_factory=list)
  group_by: list[str] = Field(default_factory=list)
  metrics: list[str] = Field(default_factory=lambda: list(DEFAULT_METRICS))
  order_by: list[OrderBy] = Field(default_factory=list)
  limit: int = 200

  @field_validator("group_by")
  @classmethod
  def group_ok(cls, v: list[str]) -> list[str]:
    if len(v) > 6:
      raise ValueError("Максимум 6 измерений группировки")
    seen = set()
    out = []
    for field in v:
      if field not in GROUP_FIELDS:
        raise ValueError(f"Недопустимое поле группировки: {field}")
      if field in seen:
        continue
      seen.add(field)
      out.append(field)
    return out

  @field_validator("metrics")
  @classmethod
  def metrics_ok(cls, v: list[str]) -> list[str]:
    if not v:
      return list(DEFAULT_METRICS)
    out = []
    for m in v:
      if m not in METRICS:
        raise ValueError(f"Неизвестная метрика: {m}")
      if m not in out:
        out.append(m)
    return out

  @field_validator("limit")
  @classmethod
  def limit_ok(cls, v: int) -> int:
    if v < 1 or v > 1000:
      raise ValueError("limit должен быть от 1 до 1000")
    return v

  @model_validator(mode="after")
  def defaults(self) -> "QueryRequest":
    if not self.order_by:
      preferred = "bid_requests" if "bid_requests" in self.metrics else self.metrics[0]
      if preferred in self.group_by:
        preferred = self.metrics[0]
      self.order_by = [OrderBy(field=preferred, dir="desc")]
    return self


class FilterValuesRequest(BaseModel):
  field: str
  period: Period = Field(default_factory=Period)
  timezone: str = "Europe/Moscow"
  filters: list[FilterClause] = Field(default_factory=list)
  search: str = ""
  limit: int = 100

  @field_validator("field")
  @classmethod
  def field_ok(cls, v: str) -> str:
    if v not in FILTER_FIELDS:
      raise ValueError(f"Недопустимое поле: {v}")
    return v

  @field_validator("limit")
  @classmethod
  def limit_ok(cls, v: int) -> int:
    # Select-all over search may need a larger page from the daily dict.
    return max(1, min(v, 5000))


class TimeSeriesRequest(BaseModel):
  period: Period = Field(default_factory=Period)
  timezone: str = "Europe/Moscow"
  filters: list[FilterClause] = Field(default_factory=list)
  metric: str = "bid_requests"

  @field_validator("metric")
  @classmethod
  def metric_ok(cls, v: str) -> str:
    if v not in METRICS:
      raise ValueError(f"Неизвестная метрика: {v}")
    return v


def resolve_period(period: Period, tz_name: str = "Europe/Moscow") -> tuple[date, date]:
  tz = ZoneInfo(tz_name)
  today = datetime.now(tz).date()
  preset = (period.preset or "yesterday").lower()

  if preset == "today":
    return today, today
  if preset == "yesterday":
    d = today - timedelta(days=1)
    return d, d
  if preset == "last_7d":
    return today - timedelta(days=6), today
  if preset in ("last_14d", "last_30d"):
    # last_30d kept as alias → clamped to cube TTL 15d window (14+today).
    return today - timedelta(days=13), today
  if preset == "custom":
    if not period.start or not period.end:
      raise ValueError("Для custom укажите start и end")
    if period.start > period.end:
      raise ValueError("start должен быть ≤ end")
    if (period.end - period.start).days > 14:
      raise ValueError("Максимальное окно — 15 дней (TTL куба)")
    return period.start, period.end
  raise ValueError(f"Неизвестный пресет периода: {preset}")


def _quote_ident(name: str) -> str:
  return name  # whitelist-only identifiers


def _literal(value: Any) -> str:
  if isinstance(value, bool):
    return "1" if value else "0"
  if isinstance(value, (int, float)) and not isinstance(value, bool):
    return str(value)
  text = str(value)
  return "'" + text.replace("\\", "\\\\").replace("'", "\\'") + "'"


def build_where(
  start: date, end: date, filters: list[FilterClause], skip_field: Optional[str] = None
) -> str:
  parts = [
    f"event_date >= {_literal(start.isoformat())}",
    f"event_date <= {_literal(end.isoformat())}",
  ]
  for clause in filters:
    if skip_field and clause.field == skip_field:
      continue
    if not clause.values and clause.op == "in":
      continue
    field = _quote_ident(clause.field)
    if clause.field == "user_known":
      val = clause.values[0] if clause.values else None
      if val in (None, "", "any"):
        continue
      parts.append(f"{field} = {1 if str(val) in ('1', 'true', 'True', 'yes') else 0}")
      continue
    if clause.op == "in":
      vals = ", ".join(_literal(v) for v in clause.values)
      parts.append(f"{field} IN ({vals})")
    elif clause.op == "contains":
      needle = str(clause.values[0]) if clause.values else ""
      parts.append(f"positionCaseInsensitive({field}, {_literal(needle)}) > 0")
    else:
      raise ValueError(f"Неподдерживаемый op: {clause.op}")
  return " AND ".join(parts)


def build_query_sql(req: QueryRequest, view: str, hard_max: int) -> tuple[str, str, dict]:
  start, end = resolve_period(req.period, req.timezone)
  where = build_where(start, end, req.filters)
  limit = min(req.limit, hard_max)

  high_card = [f for f in req.group_by if f in HIGH_CARDINALITY]
  warning = None
  if len(high_card) > 3:
    warning = (
      "Выбрано много high-cardinality полей — применён жёсткий LIMIT"
    )
    limit = min(limit, 200)

  select_dims = [f"{_quote_ident(f)} AS {f}" for f in req.group_by]
  select_metrics = [f"{METRICS[m]['expr']} AS {m}" for m in req.metrics]
  select_list = ", ".join(select_dims + select_metrics)

  group_sql = ""
  if req.group_by:
    group_sql = " GROUP BY " + ", ".join(_quote_ident(f) for f in req.group_by)

  order_parts = []
  allowed_order = set(req.group_by) | set(req.metrics)
  for ob in req.order_by:
    field = ob.field
    if field not in allowed_order:
      if field in METRICS and field not in req.metrics:
        continue
      if field not in GROUP_FIELDS and field not in METRICS:
        continue
    order_parts.append(f"{_quote_ident(field)} {ob.dir.upper()}")
  if not order_parts:
    order_parts.append(f"{req.metrics[0]} DESC")
  order_sql = " ORDER BY " + ", ".join(order_parts)

  rows_sql = (
    f"SELECT {select_list} FROM {view} WHERE {where}"
    f"{group_sql}{order_sql} LIMIT {int(limit)}"
  )

  totals_metrics = ", ".join(f"{METRICS[m]['expr']} AS {m}" for m in req.metrics)
  totals_sql = f"SELECT {totals_metrics} FROM {view} WHERE {where}"

  meta = {
    "period": {"start": start.isoformat(), "end": end.isoformat()},
    "warning": warning,
    "limit": limit,
  }
  return rows_sql, totals_sql, meta


def build_filter_values_sql(
  req: FilterValuesRequest, view: str
) -> tuple[str, date, date]:
  """Legacy live DISTINCT over the planning view (fallback)."""
  start, end = resolve_period(req.period, req.timezone)
  where = build_where(start, end, req.filters, skip_field=req.field)
  field = _quote_ident(req.field)
  search = (req.search or "").strip()
  if search:
    where += f" AND positionCaseInsensitive(toString({field}), {_literal(search)}) > 0"
  sql = (
    f"SELECT {field} AS value, toString({field}) AS label, "
    f"sum(bid_requests) AS bid_requests "
    f"FROM {view} WHERE {where} "
    f"GROUP BY {field} ORDER BY bid_requests DESC LIMIT {int(req.limit)}"
  )
  return sql, start, end


def build_filter_dict_sql(req: FilterValuesRequest, dict_table: str) -> str:
  """Read unique slice values from the daily dictionary table."""
  field = _quote_ident(req.field)
  search = (req.search or "").strip()
  where = [f"dim = {_literal(field)}"]
  if search:
    # contains / LIKE over value and human label
    needle = _literal(f"%{search}%")
    where.append(f"(value ILIKE {needle} OR label ILIKE {needle})")
  where_sql = " AND ".join(where)
  # FINAL already collapses ReplacingMergeTree to one row per (dim, value).
  return (
    f"SELECT value, label, bid_requests "
    f"FROM {dict_table} FINAL "
    f"WHERE {where_sql} "
    f"ORDER BY bid_requests DESC, value "
    f"LIMIT {int(req.limit)}"
  )


def build_time_series_sql(req: TimeSeriesRequest, view: str) -> tuple[str, date, date]:
  start, end = resolve_period(req.period, req.timezone)
  where = build_where(start, end, req.filters)
  metric_expr = METRICS[req.metric]["expr"]
  sql = (
    f"SELECT event_date AS day, {metric_expr} AS value "
    f"FROM {view} WHERE {where} "
    f"GROUP BY event_date ORDER BY event_date"
  )
  return sql, start, end
