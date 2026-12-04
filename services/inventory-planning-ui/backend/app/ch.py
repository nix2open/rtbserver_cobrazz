from __future__ import annotations

import threading
import time
from typing import Any, Optional

import clickhouse_connect

from .config import Settings


class ClickHouse:
  """Thread-local ClickHouse clients — concurrent queries need separate sessions."""

  def __init__(self, settings: Settings):
    self.settings = settings
    self._local = threading.local()

  def client(self):
    client = getattr(self._local, "client", None)
    if client is None:
      client = clickhouse_connect.get_client(
        host=self.settings.clickhouse_host,
        port=self.settings.clickhouse_port,
        username=self.settings.clickhouse_user,
        password=self.settings.clickhouse_password or "",
        database=self.settings.clickhouse_database,
        connect_timeout=10,
        send_receive_timeout=self.settings.query_timeout_sec,
      )
      self._local.client = client
    return client

  def query(self, sql: str) -> tuple[list[dict[str, Any]], int]:
    started = time.perf_counter()
    result = self.client().query(sql)
    elapsed_ms = int((time.perf_counter() - started) * 1000)
    cols = list(result.column_names)
    rows = [dict(zip(cols, row)) for row in result.result_rows]
    return rows, elapsed_ms

  def command(self, sql: str) -> None:
    self.client().command(sql)

  def scalar(self, sql: str) -> Any:
    rows, _ = self.query(sql)
    if not rows:
      return None
    return next(iter(rows[0].values()))

  def health(self) -> dict:
    # Keep health cheap: full min/max over the planning view is multi-second.
    try:
      self.scalar("SELECT 1")
      return {"ok": True, "clickhouse": "ok"}
    except Exception as exc:
      return {"ok": False, "clickhouse": "error", "error": str(exc)}

  def date_bounds(self, view: str, ttl_sec: float = 300.0) -> dict[str, Any]:
    now = time.monotonic()
    cached = getattr(self, "_bounds_cache", None)
    if (
      isinstance(cached, dict)
      and cached.get("view") == view
      and now - float(cached.get("ts", 0)) < ttl_sec
    ):
      return cached["row"]
    rows, _ = self.query(
      f"SELECT min(event_date) AS min_date, max(event_date) AS max_date FROM {view}"
    )
    row = rows[0] if rows else {}
    self._bounds_cache = {"view": view, "ts": now, "row": row}
    return row


_ch: Optional[ClickHouse] = None
_ch_lock = threading.Lock()


def get_ch(settings: Settings) -> ClickHouse:
  global _ch
  if _ch is None:
    with _ch_lock:
      if _ch is None:
        _ch = ClickHouse(settings)
  return _ch
