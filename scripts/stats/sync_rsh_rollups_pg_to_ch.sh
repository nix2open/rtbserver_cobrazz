#!/usr/bin/env bash
# Sync RSH-derived rollup vitrines from Postgres → ClickHouse `stat`.
#
# Filled on postdb00 by merger → _propagate_rshtmp_data (advertiserstats*,
# publisherstats*, ispstats*, campaignstats*, ccgstats*, …). Use for ongoing
# auto-fill while CH dual-write covers raw LG stats.
#
# Defaults: last 3 days through DATE_TO (inclusive).
#   LOOKBACK_DAYS=3 DATE_TO=2026-12-03 ./sync_rsh_rollups_pg_to_ch.sh
#   FORCE_REPLACE=1  # delete matching days in CH before insert (default)
#
# Requires: PGPASSWORD, psql, clickhouse-client (run on postdb00).

set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)

export DATE_TO=${DATE_TO:-$(date +%F)}
LOOKBACK_DAYS=${LOOKBACK_DAYS:-3}
if [[ -z "${DATE_FROM:-}" ]]; then
  if date -d "${DATE_TO} -${LOOKBACK_DAYS} days" +%F >/dev/null 2>&1; then
    DATE_FROM=$(date -d "${DATE_TO} -${LOOKBACK_DAYS} days" +%F)
  else
    DATE_FROM=$(date -v-"${LOOKBACK_DAYS}"d -j -f %F "${DATE_TO}" +%F)
  fi
fi
export DATE_FROM
export FORCE_REPLACE=${FORCE_REPLACE:-1}
export CLICKHOUSE_HOST=${CLICKHOUSE_HOST:-click00}
export CLICKHOUSE_DB=${CLICKHOUSE_DB:-stat}
export PGHOST=${PGHOST:-127.0.0.1}
export PGUSER=${PGUSER:-ro}
export PGDATABASE=${PGDATABASE:-stat}

if [[ -z "${PGPASSWORD:-}" ]]; then
  echo "PGPASSWORD is required" >&2
  exit 1
fi

export TABLES
TABLES=$(python3 - <<PY
import importlib.util
spec = importlib.util.spec_from_file_location(
  "bf", "${SCRIPT_DIR}/pg_stats_to_clickhouse_backfill.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
print(",".join(mod.RSH_ROLLUPS))
PY
)

echo "Sync RSH rollups ${DATE_FROM}..${DATE_TO} → ${CLICKHOUSE_HOST}/${CLICKHOUSE_DB}"
echo "Tables: ${TABLES}"
exec python3 "${SCRIPT_DIR}/pg_stats_to_clickhouse_backfill.py"
