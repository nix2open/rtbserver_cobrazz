#!/usr/bin/env bash
# Backfill Postgres stat.* -> ClickHouse database `stat` (PG mirror).
# Run on postdb00 (psql local + clickhouse-client to click00).
#
# Default window: 6 months ending DATE_TO (inclusive).
#   DATE_FROM=2026-06-03 DATE_TO=2026-12-03 ./pg_stats_to_clickhouse_backfill.sh
#
# Optional:
#   TABLES=passbackstats,requeststatshourly
#   FORCE_REPLACE=1   # delete day in CH before insert
#   DRY_RUN=1

set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
export DATE_TO=${DATE_TO:-2026-12-03}
if [[ -z "${DATE_FROM:-}" ]]; then
  if date -d "${DATE_TO} -6 months" +%F >/dev/null 2>&1; then
    DATE_FROM=$(date -d "${DATE_TO} -6 months" +%F)
  else
    DATE_FROM=$(date -v-6m -j -f %F "${DATE_TO}" +%F)
  fi
fi
export DATE_FROM
export CLICKHOUSE_HOST=${CLICKHOUSE_HOST:-click00}
export CLICKHOUSE_DB=${CLICKHOUSE_DB:-stat}
export PGHOST=${PGHOST:-127.0.0.1}
export PGUSER=${PGUSER:-ro}
export PGDATABASE=${PGDATABASE:-stat}

if [[ -z "${PGPASSWORD:-}" ]]; then
  echo "PGPASSWORD is required" >&2
  exit 1
fi

exec python3 "${SCRIPT_DIR}/pg_stats_to_clickhouse_backfill.py"
