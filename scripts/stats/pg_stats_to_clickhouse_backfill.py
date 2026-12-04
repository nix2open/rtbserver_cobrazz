#!/usr/bin/env python3
"""Backfill Postgres stat.* tables into ClickHouse database `stat` (PG mirror).

Designed to run on postdb00 (has psql + clickhouse-client -> click00).
Compatible with Python 3.6+.

Example:
  DATE_FROM=2026-06-03 DATE_TO=2026-12-03 \\
  CLICKHOUSE_HOST=click00 \\
  python3 pg_stats_to_clickhouse_backfill.py
"""

import datetime as dt
import os
import subprocess
import sys
from typing import Dict, List, Optional, Sequence, Tuple


DATE_FROM = os.environ.get("DATE_FROM", "2026-06-03")
DATE_TO = os.environ.get("DATE_TO", "2026-12-03")
PGHOST = os.environ.get("PGHOST", "127.0.0.1")
PGPORT = os.environ.get("PGPORT", "5432")
PGUSER = os.environ.get("PGUSER", "ro")
PGDATABASE = os.environ.get("PGDATABASE", "stat")
PGPASSWORD = os.environ.get("PGPASSWORD", "")
CH_HOST = os.environ.get("CLICKHOUSE_HOST", "click00")
CH_DB = os.environ.get("CLICKHOUSE_DB", "stat")
TABLE_FILTER = os.environ.get("TABLES", "").strip()  # comma-separated optional
DRY_RUN = os.environ.get("DRY_RUN", "0") == "1"
FORCE_REPLACE = os.environ.get("FORCE_REPLACE", "0") == "1"

# table -> (date_column, is_timestamp)
# date filter: [day, day+1) on this column
#
# RSH rollups (filled on postdb00 by merger saverequeststatshourly →
# statdml._propagate_rshtmp_data / store_aggregated_data) are included so CH
# gets the same reporting vitrines as PG (advertiserstats*, publisherstats*, …).
TABLES: Dict[str, Tuple[str, bool]] = {
  "actionrequests": ("action_date", True),
  "actionstats": ("action_date", True),
  # --- RSH rollup vitrines ---
  "advertiserdevicestatsdaily": ("adv_sdate", False),
  "advertiserstatsdaily": ("adv_sdate", False),
  "advertiserstatsdailycountry": ("country_sdate", False),
  "advertiserstatsmonthly": ("adv_sdate", False),
  "advertiserstatstotal": ("", False),  # cumulative snapshot
  "advertiserstatstotalbi": ("", False),
  "advertiseruserstats": ("adv_sdate", False),
  "campaignstatsdaily": ("adv_sdate", True),  # timestamp in PG
  "campaignstatsdailycountry": ("country_sdate", False),
  "campaignuserstats": ("adv_sdate", False),
  "ccgchannelusagestatsdaily": ("sdate", False),
  "ccgchannelusagestatstotal": ("", False),
  "ccgdevicestatsdaily": ("adv_sdate", False),
  "ccgkeywordstatshourly": ("sdate", True),
  "ccgselectionfailure": ("adv_sdate", False),
  "ccgsitereferrerstats": ("adv_sdate", False),
  "ccgsiteusagestatstotal": ("", False),
  "ccgstatsdaily": ("adv_sdate", False),
  "ccgstatsdailycountry": ("country_sdate", False),
  "ccgstatstotal": ("", False),
  "ccguserstats": ("adv_sdate", False),
  "ccpubstatsdaily": ("adv_sdate", False),
  "ccuserstats": ("adv_sdate", False),
  "channelcountstats": ("isp_sdate", False),
  "channelimpinventory": ("sdate", False),
  "channelinventory": ("sdate", False),
  "channelinventorybycpm": ("sdate", False),
  "channelinventoryestimstats": ("sdate", False),
  "channeloverlapuserstats": ("sdate", False),
  "channeltriggerstats": ("sdate", False),
  "channelusagestatshourly": ("sdate", True),
  "cmprequeststatshourly": ("sdate", True),
  "colostats": ("", False),  # snapshot, no date — full copy once
  "colouserstats": ("isp_sdate", False),
  "devicechannelcountstats": ("isp_sdate", False),
  "expressionperformance": ("sdate", False),
  "globalcolouserstats": ("global_sdate", False),
  "historyctrstatshourly": ("sdate", True),
  "historyctrstatstotal": ("", False),
  "historyctrstatstow": ("", False),
  "ispcampaignstatsdaily": ("isp_sdate", False),
  "ispstatsdaily": ("isp_sdate", False),
  "ispstatsdailycountry": ("country_sdate", False),
  "ispstatstotal": ("", False),
  "ispstatstotalbi": ("", False),
  "pageloadsdaily": ("country_sdate", False),
  "passbackstats": ("sdate", True),
  "publisherstatsdaily": ("pub_sdate", False),
  "publisherstatsdailycountry": ("country_sdate", False),
  "publisherstatstotal": ("", False),
  "publisherstatstotalbi": ("", False),
  "requeststatsdailycountry": ("country_sdate", False),
  "requeststatsdailyisp": ("isp_sdate", False),
  "requeststatshourly": ("stimestamp", True),
  "searchenginestatsdaily": ("sdate", False),
  "searchtermstatsdaily": ("sdate", False),
  "siteuserstats": ("isp_sdate", False),
  "tagauctionstats": ("pub_sdate", False),
  "tagpositionstats": ("pub_sdate", False),
  "useragentstats": ("sdate", False),
  "userpropertystatshourly": ("stimestamp", True),
  "webstats": ("stimestamp", True),
}

# Convenience filter for rollup-only runs:
#   TABLES=$(python3 -c 'from pg_stats_to_clickhouse_backfill import RSH_ROLLUPS; print(",".join(RSH_ROLLUPS))')
RSH_ROLLUPS = [
  "advertiserdevicestatsdaily",
  "advertiserstatsdaily",
  "advertiserstatsdailycountry",
  "advertiserstatsmonthly",
  "advertiserstatstotal",
  "advertiserstatstotalbi",
  "campaignstatsdaily",
  "campaignstatsdailycountry",
  "ccgchannelusagestatsdaily",
  "ccgchannelusagestatstotal",
  "ccgdevicestatsdaily",
  "ccgsiteusagestatstotal",
  "ccgstatsdaily",
  "ccgstatsdailycountry",
  "ccgstatstotal",
  "ccpubstatsdaily",
  "historyctrstatshourly",
  "historyctrstatstotal",
  "historyctrstatstow",
  "ispcampaignstatsdaily",
  "ispstatsdaily",
  "ispstatsdailycountry",
  "ispstatstotal",
  "ispstatstotalbi",
  "publisherstatsdaily",
  "publisherstatsdailycountry",
  "publisherstatstotal",
  "publisherstatstotalbi",
  "requeststatsdailycountry",
  "requeststatsdailyisp",
]

# Skip tables that already live in default.* with incompatible schemas
SKIP_EXISTING_DEFAULT = set()


def log(msg: str) -> None:
  print(f"[{dt.datetime.now().isoformat(timespec='seconds')}] {msg}", flush=True)


def run(cmd, input_bytes=None, check=True):
  env = os.environ.copy()
  if PGPASSWORD:
    env["PGPASSWORD"] = PGPASSWORD
  return subprocess.run(
    list(cmd),
    input=input_bytes,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    check=check,
    env=env,
  )


def psql(sql: str, tuples_only: bool = False) -> str:
  cmd = [
    "psql", "-h", PGHOST, "-p", PGPORT, "-U", PGUSER, "-d", PGDATABASE,
    "-v", "ON_ERROR_STOP=1", "-P", "pager=off",
  ]
  if tuples_only:
    cmd += ["-At"]
  cmd += ["-c", sql]
  proc = run(cmd)
  if proc.returncode != 0:
    raise RuntimeError(proc.stderr.decode("utf-8", "replace") or "psql failed")
  return proc.stdout.decode("utf-8", "replace")


def ch(sql: str, check: bool = True) -> str:
  cmd = ["clickhouse-client", "-h", CH_HOST, "--database", CH_DB, "-q", sql]
  # database may not exist yet for first call — allow default
  if sql.strip().upper().startswith("CREATE DATABASE"):
    cmd = ["clickhouse-client", "-h", CH_HOST, "-q", sql]
  proc = run(cmd, check=False)
  if check and proc.returncode != 0:
    raise RuntimeError(proc.stderr.decode("utf-8", "replace") or "clickhouse failed")
  return proc.stdout.decode("utf-8", "replace")


def pg_type_to_ch(udt: str, data_type: str) -> str:
  if udt in ("int2",):
    return "Int16"
  if udt in ("int4",):
    return "Int32"
  if udt in ("int8",):
    return "Int64"
  if udt in ("bool",):
    return "UInt8"
  if udt in ("date",):
    return "Date"
  if udt in ("timestamp", "timestamptz"):
    return "DateTime('UTC')"
  if udt in ("numeric", "float4", "float8"):
    return "Decimal(38, 8)"
  if udt in ("bpchar",):
    return "LowCardinality(String)"
  if udt in ("varchar", "text", "name"):
    return "String"
  if "timestamp" in data_type:
    return "DateTime('UTC')"
  if data_type == "date":
    return "Date"
  if data_type == "boolean":
    return "UInt8"
  return "String"


def fetch_columns(table: str) -> List[Tuple[str, str, str]]:
  sql = f"""
SELECT column_name, data_type, udt_name
FROM information_schema.columns
WHERE table_schema = 'stat' AND table_name = '{table}'
ORDER BY ordinal_position;
"""
  out = psql(sql, tuples_only=True).strip()
  rows = []
  for line in out.splitlines():
    if not line.strip():
      continue
    name, data_type, udt = line.split("|")
    rows.append((name, data_type, udt))
  if not rows:
    raise RuntimeError(f"No columns for stat.{table}")
  return rows


def build_create(table: str, cols: List[Tuple[str, str, str]], date_col: str) -> str:
  metric_hints = {
    "imps", "requests", "clicks", "actions", "passbacks", "hits", "count",
    "unique_users", "text_unique_users", "display_unique_users",
    "network_unique_users", "profiling_unique_users", "unique_hids",
    "users_count", "user_count", "page_loads", "utilized_page_loads",
    "action_request_count", "approximated_imps", "approximated_clicks",
    "imps_verified", "video_start", "video_view", "video_q1", "video_mid",
    "video_q3", "video_complete", "video_skip", "video_pause", "video_mute",
    "video_unmute", "video_resume", "video_fullscreen", "video_error",
    "impops", "impops_user_count", "imps_user_count", "imps_other",
    "imps_other_user_count", "impops_no_imp", "impops_no_imp_user_count",
    "active_user_count", "total_user_count", "users_regular", "users_from_now",
    "hits_urls", "hits_kws", "hits_search_kws", "hits_url_kws", "hits_empty_page",
    "adv_credited_imps", "adv_credited_clicks", "adv_credited_actions",
    "credited_imps", "credited_clicks", "credited_actions",
    "pub_credited_imps", "invalid_imps", "invalid_requests", "invalid_clicks",
    "imps_unverified", "profiling_requests", "revenue",
  }
  amount_hints = (
    "amount", "revenue", "ecpm", "value", "cur_value", "sum_ecpm", "match_level",
    "credited_",
  )

  col_sql = []
  dims = []
  for name, data_type, udt in cols:
    ch_type = pg_type_to_ch(udt, data_type)
    if name in ("country_code", "user_status", "ccg_type", "channel_type",
                "trigger_type", "result", "source", "pub_country_code",
                "adv_country_code", "channel_country_code", "tag_group", "monwy"):
      ch_type = "LowCardinality(String)"
    col_sql.append(f"`{name}` {ch_type}")
    is_metric = name in metric_hints or any(h in name for h in amount_hints)
    if not is_metric:
      dims.append(name)

  if not dims:
    dims = [cols[0][0]]

  engine = "ReplacingMergeTree" if table == "colostats" else "SummingMergeTree"
  parts = [
    f"CREATE TABLE IF NOT EXISTS `{CH_DB}`.`{table}` (",
    ", ".join(col_sql),
    f") ENGINE = {engine}",
  ]
  if date_col:
    if any(c[0] == date_col and c[2] == "date" for c in cols):
      parts.append(f"PARTITION BY toYYYYMM(`{date_col}`)")
    else:
      parts.append(f"PARTITION BY toYYYYMM(toDate(`{date_col}`))")
  parts.append(f"ORDER BY ({', '.join('`' + d + '`' for d in dims)})")
  parts.append("SETTINGS index_granularity = 8192")
  return " ".join(parts)


def daterange(start: dt.date, end: dt.date):
  cur = start
  while cur <= end:
    yield cur
    cur += dt.timedelta(days=1)


def ensure_schema(table: str) -> List[Tuple[str, str, str]]:
  cols = fetch_columns(table)
  date_col, _ = TABLES[table]
  ddl = build_create(table, cols, date_col)
  if DRY_RUN:
    log(f"DRY DDL {table}: {ddl[:180]}...")
    return cols
  ch(ddl)
  return cols


def delete_day(table: str, day: dt.date, date_col: str, is_ts: bool) -> None:
  if not date_col:
    ch(f"TRUNCATE TABLE `{CH_DB}`.`{table}`")
    return
  if is_ts:
    start = f"{day.isoformat()} 00:00:00"
    end = f"{(day + dt.timedelta(days=1)).isoformat()} 00:00:00"
    where = f"`{date_col}` >= toDateTime('{start}', 'UTC') AND `{date_col}` < toDateTime('{end}', 'UTC')"
  else:
    where = f"`{date_col}` = toDate('{day.isoformat()}')"
  ch(f"ALTER TABLE `{CH_DB}`.`{table}` DELETE WHERE {where}")
  # lightweight delete is async; for exactness wait briefly is optional


def select_expr(name, data_type, udt):
  # Normalize PG types for ClickHouse CSVWithNames.
  if udt == "bool" or data_type == "boolean":
    return "CASE WHEN {0} IS NULL THEN 0 WHEN {0} THEN 1 ELSE 0 END AS {0}".format(name)
  if udt in ("timestamp", "timestamptz") or "timestamp" in data_type:
    return "to_char({0}, 'YYYY-MM-DD HH24:MI:SS') AS {0}".format(name)
  if udt == "date" or data_type == "date":
    return "to_char({0}, 'YYYY-MM-DD') AS {0}".format(name)
  return name


def copy_day(table, day, cols, date_col, is_ts):
  col_list = ", ".join(select_expr(n, dt_, u) for (n, dt_, u) in cols)
  if date_col:
    if is_ts:
      where = (
        f"{date_col} >= TIMESTAMP '{day.isoformat()} 00:00:00' "
        f"AND {date_col} < TIMESTAMP '{(day + dt.timedelta(days=1)).isoformat()} 00:00:00'"
      )
    else:
      where = f"{date_col} = DATE '{day.isoformat()}'"
    select_sql = f"SELECT {col_list} FROM stat.{table} WHERE {where}"
  else:
    select_sql = f"SELECT {col_list} FROM stat.{table}"

  copy_sql = f"COPY ({select_sql}) TO STDOUT WITH (FORMAT csv, HEADER true)"
  psql_cmd = [
    "psql", "-h", PGHOST, "-p", PGPORT, "-U", PGUSER, "-d", PGDATABASE,
    "-v", "ON_ERROR_STOP=1", "-c", copy_sql,
  ]
  ch_cmd = [
    "clickhouse-client", "-h", CH_HOST, "--database", CH_DB,
    "--query", f"INSERT INTO `{table}` FORMAT CSVWithNames",
    "--max_insert_block_size", "1000000",
    "--input_format_allow_errors_num", "0",
  ]

  if DRY_RUN:
    log("DRY copy {0} {1}: {2}...".format(table, day, select_sql[:120]))
    return 0

  env = os.environ.copy()
  if PGPASSWORD:
    env["PGPASSWORD"] = PGPASSWORD

  # Stream psql COPY -> clickhouse INSERT (no temp file).
  p1 = subprocess.Popen(psql_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
  p2 = subprocess.Popen(ch_cmd, stdin=p1.stdout, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
  if p1.stdout is not None:
    p1.stdout.close()
  out2, err2 = p2.communicate()
  err1 = p1.stderr.read() if p1.stderr is not None else b""
  rc1 = p1.wait()
  if rc1 != 0:
    raise RuntimeError(err1.decode("utf-8", "replace") or "psql COPY failed")
  if p2.returncode != 0:
    raise RuntimeError(err2.decode("utf-8", "replace") or "clickhouse INSERT failed")
  # Row count via cheap PG count for the same day filter (optional, can be slow).
  # Return -1 unknown; caller logs day completion.
  return -1


def main() -> int:
  start = dt.datetime.strptime(DATE_FROM, "%Y-%m-%d").date()
  end = dt.datetime.strptime(DATE_TO, "%Y-%m-%d").date()
  if end < start:
    raise SystemExit("DATE_TO < DATE_FROM")

  tables = list(TABLES.keys())
  if TABLE_FILTER:
    wanted = {t.strip() for t in TABLE_FILTER.split(",") if t.strip()}
    tables = [t for t in tables if t in wanted]

  log(f"Backfill {DATE_FROM}..{DATE_TO} → {CH_HOST}/{CH_DB} tables={len(tables)}")
  if not DRY_RUN:
    ch(f"CREATE DATABASE IF NOT EXISTS `{CH_DB}`")

  # Heavy tables last.
  heavy = [
    "actionrequests", "actionstats", "webstats", "userpropertystatshourly",
    "channelusagestatshourly", "cmprequeststatshourly", "requeststatshourly",
  ]
  light = [t for t in tables if t not in heavy]
  tables = light + [t for t in heavy if t in tables]

  for table in tables:
    date_col, is_ts = TABLES[table]
    log(f"== {table} ==")
    cols = ensure_schema(table)

    if not date_col:
      if not DRY_RUN:
        ch(f"TRUNCATE TABLE IF EXISTS `{CH_DB}`.`{table}`")
      n = copy_day(table, start, cols, date_col, is_ts)
      log(f"{table}: snapshot rows≈{n}")
      continue

    total = 0
    for day in daterange(start, end):
      try:
        if (not DRY_RUN) and FORCE_REPLACE:
          delete_day(table, day, date_col, is_ts)
        n = copy_day(table, day, cols, date_col, is_ts)
        if n > 0:
          total += n
        log("{0} {1}: ok rows={2} cum≈{3}".format(table, day, n, total))
      except Exception as exc:
        log("ERROR {0} {1}: {2}".format(table, day, exc))
        raise
    log("{0}: done cum≈{1}".format(table, total))

  log("ALL DONE")
  return 0


if __name__ == "__main__":
  sys.exit(main())
