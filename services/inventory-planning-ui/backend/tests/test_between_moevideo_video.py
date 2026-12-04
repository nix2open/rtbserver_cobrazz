"""Pinned scenario: Between/MoeVideo × Video inventory × Geo × Device.

Between/MoeVideo are ssp_id values (btw / moevideo) in inventory_events_sample;
Video inventory is ad_format = vast.
"""

from __future__ import annotations

import os
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from app.meta import BETWEEN_MOEVIDEO_SSPS, DEFAULT_METRICS, METRICS  # noqa: E402
from app.query import QueryRequest, build_query_sql  # noqa: E402


ALL_METRICS = list(METRICS.keys())

SCENARIO = {
  "period": {"preset": "last_7d"},
  "timezone": "Europe/Moscow",
  "filters": [
    {"field": "ssp_id", "op": "in", "values": BETWEEN_MOEVIDEO_SSPS},
    {"field": "ad_format", "op": "in", "values": ["vast"]},
  ],
  "group_by": ["country", "device_type"],
  "metrics": ALL_METRICS,
  "order_by": [{"field": "bid_requests", "dir": "desc"}],
  "limit": 200,
}


def test_scenario_constants():
  assert "btw" in BETWEEN_MOEVIDEO_SSPS
  assert "moevideo" in BETWEEN_MOEVIDEO_SSPS
  assert set(DEFAULT_METRICS).issubset(METRICS)


def test_build_sql_contains_expected_predicates():
  req = QueryRequest.model_validate(SCENARIO)
  rows_sql, totals_sql, meta = build_query_sql(
    req, "v_inventory_planning_daily", hard_max=1000
  )
  assert "country" in rows_sql and "device_type" in rows_sql
  assert "ssp_id IN" in rows_sql
  assert "vast" in rows_sql
  assert "GROUP BY country, device_type" in rows_sql
  for metric in ("imps", "bid_requests", "avg_win_cpm", "bidfloor_p05", "spend"):
    assert metric in rows_sql
  assert meta["period"]["start"] <= meta["period"]["end"]
  assert "FROM v_inventory_planning_daily WHERE" in totals_sql


@pytest.mark.integration
def test_live_query_against_clickhouse():
  """Optional live check — skipped unless INV_PLAN_LIVE=1."""
  if os.environ.get("INV_PLAN_LIVE") != "1":
    pytest.skip("Set INV_PLAN_LIVE=1 to run against ClickHouse")

  from app.auth import AuthUser, create_session_token
  from app.ch import get_ch
  from app.config import get_settings
  import httpx

  get_settings.cache_clear()
  settings = get_settings()
  token = create_session_token(
    settings, AuthUser(email="test@local", user_id=1, display_name="test")
  )
  base = os.environ.get("INV_PLAN_BASE", "http://127.0.0.1:3081")
  with httpx.Client(timeout=90.0) as client:
    resp = client.post(
      f"{base}/api/v1/query",
      json=SCENARIO,
      cookies={settings.cookie_name: token},
    )
  assert resp.status_code == 200, resp.text
  data = resp.json()
  assert data["meta"]["row_count"] >= 1
  assert (
    (data["totals"].get("bid_requests") or 0) > 0
    or (data["totals"].get("imps") or 0) > 0
  )
  assert set(data["group_by"]) == {"country", "device_type"}
  assert "imps" in data["metrics"]

  # Concurrent health: query + filter-values must not share a broken session.
  with httpx.Client(timeout=90.0) as client:
    r1 = client.post(
      f"{base}/api/v1/filter-values",
      json={"field": "ssp_id", "search": "Moe", "limit": 50},
      cookies={settings.cookie_name: token},
    )
    r2 = client.post(
      f"{base}/api/v1/time_series",
      json={
        "period": SCENARIO["period"],
        "filters": SCENARIO["filters"],
        "metric": "bid_requests",
      },
      cookies={settings.cookie_name: token},
    )
    r3 = client.post(
      f"{base}/api/v1/filter-values",
      json={"field": "os", "search": "and", "limit": 20},
      cookies={settings.cookie_name: token},
    )
    r4 = client.post(
      f"{base}/api/v1/filter-values",
      json={"field": "ad_format", "limit": 20},
      cookies={settings.cookie_name: token},
    )
    r5 = client.post(
      f"{base}/api/v1/filter-values",
      json={"field": "device_type", "limit": 20},
      cookies={settings.cookie_name: token},
    )
  assert r1.status_code == 200, r1.text
  assert r2.status_code == 200, r2.text
  assert r3.status_code == 200 and any("Android" in x["label"] for x in r3.json())
  assert r4.status_code == 200 and any("VAST" in x["label"] or x["value"] == "vast" for x in r4.json())
  assert r5.status_code == 200 and any(
    "Phone" in x["label"] or "Desktop" in x["label"] for x in r5.json()
  )
  labels = " ".join(x.get("label", "") for x in r1.json())
  assert "MoeVideo" in labels or "moevideo" in labels
