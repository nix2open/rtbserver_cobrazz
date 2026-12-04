#!/bin/bash
# Roll inventory_events_sample → inventory_planning_daily by closed UTC hours.
#
# Idempotent: each hour is inserted at most once (watermark table).
# Re-running the same hour is a no-op — AggregatingMergeTree would otherwise
# double bid_requests_smpl / sampled_rows.
#
# Usage (on adbe00):
#   inventory_events_to_planning.sh once
#   inventory_events_to_planning.sh catchup-yesterday
#   inventory_events_to_planning.sh backfill YYYY-MM-DD [YYYY-MM-DD]
#   inventory_events_to_planning.sh seed-day YYYY-MM-DD
#   inventory_events_to_planning.sh status
set -euo pipefail

CH_CONN="${INVENTORY_ROLLUP_CH_CONN:--h click00}"
LAG_HOURS="${INVENTORY_ROLLUP_LAG_HOURS:-2}"
LOCK_FILE="${INVENTORY_ROLLUP_LOCK:-/opt/foros/server/var/run/inventory_planning_rollup.lock}"
LOG_TS() { date -u '+%Y-%m-%dT%H:%M:%SZ'; }

ch() {
  # Detach stdin only for --query (safe). Do NOT redirect when the caller
  # feeds SQL via stdin (--multiquery heredoc / file).
  # shellcheck disable=SC2086
  if [[ "${1:-}" == "--query" || "${1:-}" == "-q" ]]; then
    clickhouse-client ${CH_CONN} "$@" </dev/null
  else
    clickhouse-client ${CH_CONN} "$@"
  fi
}

ensure_watermark_table_() {
  ch --query "
CREATE TABLE IF NOT EXISTS default.inventory_planning_rollup_watermark
(
  hour DateTime('UTC'),
  rolled_at DateTime('UTC') DEFAULT now('UTC'),
  sampled_rows UInt64 DEFAULT 0,
  group_keys UInt64 DEFAULT 0
)
ENGINE = ReplacingMergeTree(rolled_at)
ORDER BY hour
"
}

# Hour strings are always UTC 'YYYY-MM-DD HH:MM:SS' (see formatDateTime below).
hour_done_() {
  local hour="$1"
  local n rc=0
  n="$(ch --query \
    "SELECT count() FROM default.inventory_planning_rollup_watermark FINAL
     WHERE hour = toDateTime('${hour}', 'UTC')" 2>/dev/null)" || rc=$?
  if [[ "${rc}" -ne 0 ]]; then
    echo "$(LOG_TS) watermark lookup failed for ${hour}" >&2
    return 2
  fi
  [[ "${n}" != "0" ]]
}

roll_hour_() {
  local hour="$1"
  local hour_end sampled elapsed rc=0
  hour_end="$(ch --query \
    "SELECT formatDateTime(toDateTime('${hour}', 'UTC') + INTERVAL 1 HOUR,
              '%Y-%m-%d %H:%i:%S')")"

  hour_done_ "${hour}" || rc=$?
  if [[ "${rc}" -eq 0 ]]; then
    echo "$(LOG_TS) skip ${hour} (watermark)"
    return 0
  fi
  if [[ "${rc}" -eq 2 ]]; then
    exit 2
  fi

  sampled="$(ch --query \
    "SELECT count() FROM default.inventory_events_sample
     WHERE event_time >= toDateTime('${hour}', 'UTC')
       AND event_time < toDateTime('${hour}', 'UTC') + INTERVAL 1 HOUR")"
  if [[ "${sampled}" == "0" ]]; then
    ch --query \
      "INSERT INTO default.inventory_planning_rollup_watermark (hour, sampled_rows, group_keys)
       VALUES (toDateTime('${hour}', 'UTC'), 0, 0)"
    echo "$(LOG_TS) empty ${hour} (watermark only)"
    return 0
  fi

  echo "$(LOG_TS) roll ${hour} .. ${hour_end} rows=${sampled}"
  elapsed="$(date +%s)"
  ch --query "
INSERT INTO default.inventory_planning_daily
SELECT
  event_date,
  any(sample_tier) AS sample_tier,
  any(sample_rate) AS sample_rate,
  ssp_id,
  inventory_type,
  country,
  region,
  device_type,
  os,
  ad_format,
  size,
  publisher_id,
  domain,
  app_bundle,
  tag_id,
  user_known,
  deal_id,
  bidfloor_cur,
  make,
  model,
  os_version,
  carrier,
  language,
  connection_type,
  api,
  auction_type,
  private_auction,
  instl,
  rewarded,
  skippable,
  video_placement,
  secure,
  has_device_id,
  sumState(toUInt64(1)) AS bid_requests_smpl,
  uniqCombined64State(uid_hash) AS uniq_users_smpl,
  sumState(toUInt64(0)) AS imps,
  sumState(toFloat64(if(bidfloor > 0, bidfloor, 0))) AS bidfloor_sum,
  sumState(toUInt64(if(bidfloor > 0, 1, 0))) AS bidfloor_cnt,
  quantilesTDigestState(0.01, 0.05, 0.5)(
    toFloat64(if(bidfloor > 0, bidfloor, 0))) AS bidfloor_q,
  sumState(toFloat64(0)) AS win_price_sum,
  sumState(toUInt64(0)) AS win_cnt,
  sumState(toFloat64(0)) AS spend_sum,
  sumState(toUInt64(1)) AS sampled_rows
FROM default.inventory_events_sample
WHERE event_time >= toDateTime('${hour}', 'UTC')
  AND event_time < toDateTime('${hour}', 'UTC') + INTERVAL 1 HOUR
GROUP BY
  event_date,
  ssp_id,
  inventory_type,
  country,
  region,
  device_type,
  os,
  ad_format,
  size,
  publisher_id,
  domain,
  app_bundle,
  tag_id,
  user_known,
  deal_id,
  bidfloor_cur,
  make,
  model,
  os_version,
  carrier,
  language,
  connection_type,
  api,
  auction_type,
  private_auction,
  instl,
  rewarded,
  skippable,
  video_placement,
  secure,
  has_device_id
"
  ch --query \
    "INSERT INTO default.inventory_planning_rollup_watermark
       (hour, sampled_rows, group_keys)
     VALUES (toDateTime('${hour}', 'UTC'), ${sampled}, 0)"
  elapsed="$(( $(date +%s) - elapsed ))"
  echo "$(LOG_TS) done ${hour} ${elapsed}s"
}

# Mark day hours as already rolled without INSERT (for days rolled manually before).
list_day_hours_() {
  local day="$1"
  ch --query \
    "SELECT formatDateTime(toDateTime('${day}', 'UTC') + number * 3600,
              '%Y-%m-%d %H:%i:%S')
     FROM numbers(24)"
}

seed_day_() {
  local day="$1"
  local h rc
  local -a hours=()
  ensure_watermark_table_
  mapfile -t hours < <(list_day_hours_ "${day}")
  for h in "${hours[@]}"; do
    [[ -n "${h}" ]] || continue
    rc=0
    hour_done_ "${h}" || rc=$?
    if [[ "${rc}" -eq 0 ]]; then
      continue
    fi
    if [[ "${rc}" -eq 2 ]]; then
      exit 2
    fi
    ch --query \
      "INSERT INTO default.inventory_planning_rollup_watermark (hour, sampled_rows, group_keys)
       VALUES (toDateTime('${h}', 'UTC'), 0, 0)"
    echo "$(LOG_TS) seeded ${h}"
  done
}

backfill_day_() {
  local day="$1"
  local h too_fresh
  local -a hours=()
  ensure_watermark_table_
  mapfile -t hours < <(list_day_hours_ "${day}")
  for h in "${hours[@]}"; do
    [[ -n "${h}" ]] || continue
    too_fresh="$(ch --query \
      "SELECT if(
         toDateTime('${h}', 'UTC')
           >= toStartOfHour(now('UTC')) - INTERVAL ${LAG_HOURS} HOUR,
         1, 0)")"
    if [[ "${too_fresh}" == "1" ]]; then
      echo "$(LOG_TS) defer ${h} (lag ${LAG_HOURS}h)"
      continue
    fi
    roll_hour_ "${h}"
  done
}

cmd_once_() {
  local hour
  ensure_watermark_table_
  hour="$(ch --query \
    "SELECT formatDateTime(
       toStartOfHour(now('UTC')) - INTERVAL ${LAG_HOURS} HOUR,
       '%Y-%m-%d %H:%i:%S')")"
  roll_hour_ "${hour}"
}

cmd_catchup_yesterday_() {
  local day
  day="$(ch --query "SELECT toString(yesterday())")"
  echo "$(LOG_TS) catchup-yesterday ${day}"
  backfill_day_ "${day}"
}

cmd_status_() {
  ensure_watermark_table_
  echo "lag_hours=${LAG_HOURS}"
  ch --query "
SELECT
  'watermark' AS src,
  min(hour) AS min_h,
  max(hour) AS max_h,
  count() AS hours,
  sum(sampled_rows) AS sampled
FROM default.inventory_planning_rollup_watermark FINAL
FORMAT PrettyCompact
"
  ch --query "
SELECT
  event_date,
  sumMerge(bid_requests_smpl) AS bid_smpl,
  sumMerge(sampled_rows) AS sampled,
  sumMerge(imps) AS imps
FROM default.inventory_planning_daily
WHERE event_date >= today() - 10
GROUP BY event_date
ORDER BY event_date
FORMAT PrettyCompact
"
}

usage_() {
  cat <<'EOF'
Usage:
  inventory_events_to_planning.sh once
  inventory_events_to_planning.sh catchup-yesterday
  inventory_events_to_planning.sh backfill YYYY-MM-DD [YYYY-MM-DD]
  inventory_events_to_planning.sh seed-day YYYY-MM-DD
  inventory_events_to_planning.sh status
EOF
}

main_() {
  local cmd="${1:-}"
  mkdir -p "$(dirname "${LOCK_FILE}")"
  exec 9>"${LOCK_FILE}"
  if ! flock -n 9; then
    echo "$(LOG_TS) another rollup holds ${LOCK_FILE}" >&2
    exit 0
  fi

  case "${cmd}" in
    once)
      cmd_once_
      ;;
    catchup-yesterday)
      cmd_catchup_yesterday_
      ;;
    backfill)
      shift
      if [[ $# -lt 1 ]]; then usage_; exit 2; fi
      local d end
      d="$1"
      end="${2:-$1}"
      ensure_watermark_table_
      while true; do
        echo "$(LOG_TS) backfill day ${d}"
        backfill_day_ "${d}"
        if [[ "${d}" == "${end}" ]]; then
          break
        fi
        d="$(ch --query "SELECT toString(toDate('${d}') + 1)")"
      done
      ;;
    seed-day)
      shift
      if [[ $# -lt 1 ]]; then usage_; exit 2; fi
      seed_day_ "$1"
      ;;
    status)
      cmd_status_
      ;;
    *)
      usage_
      exit 2
      ;;
  esac
}

main_ "$@"
