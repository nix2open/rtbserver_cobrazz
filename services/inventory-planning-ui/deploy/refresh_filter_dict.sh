#!/usr/bin/env bash
# Daily rebuild of inventory_planning_filter_dict on click00.
set -euo pipefail

CH_HOST="${CLICKHOUSE_HOST:-click00}"
SQL_DIR="${SQL_DIR:-/opt/inventory-planning-ui/sql}"
LOG_DIR="${LOG_DIR:-/opt/inventory-planning-ui/logs}"
mkdir -p "$LOG_DIR"

{
  echo "$(date -Is) refresh start host=$CH_HOST"
  clickhouse-client -h "$CH_HOST" --multiquery < "$SQL_DIR/inventory_planning_filter_dict_refresh.sql"
  clickhouse-client -h "$CH_HOST" -q "
    SELECT dim, count() AS values, max(refreshed_at) AS refreshed_at
    FROM default.inventory_planning_filter_dict
    GROUP BY dim
    ORDER BY dim
    FORMAT PrettyCompact
  "
  echo "$(date -Is) refresh done"
} >>"$LOG_DIR/filter_dict_refresh.log" 2>&1
