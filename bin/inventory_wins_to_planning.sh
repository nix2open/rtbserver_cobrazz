#!/bin/bash
# Roll RImpression_recent wins (100% imps) into inventory_planning_daily.
#
# Sample rollup writes bid_requests with imps=0; this job writes imps with
# bid_requests_smpl=0. Keys often differ (colo_id vs source_id, sparse dims),
# but day-level UI totals still sum both. Never skip a day only because sample
# rows already exist — that was why recent days showed imps=0.
#
# Usage (adbe00):
#   inventory_wins_to_planning.sh once
#   inventory_wins_to_planning.sh catchup-yesterday
#   inventory_wins_to_planning.sh backfill YYYY-MM-DD [YYYY-MM-DD]
#   inventory_wins_to_planning.sh status
set -euo pipefail

CH_CONN="${INVENTORY_WINS_CH_CONN:--h click00}"
LAG_HOURS="${INVENTORY_WINS_LAG_HOURS:-3}"
LOCK_FILE="${INVENTORY_WINS_LOCK:-/opt/foros/server/var/run/inventory_wins_rollup.lock}"
LOG_TS() { date -u '+%Y-%m-%dT%H:%M:%SZ'; }

ch() {
  if [[ "${1:-}" == "--query" || "${1:-}" == "-q" ]]; then
    # shellcheck disable=SC2086
    clickhouse-client ${CH_CONN} "$@" </dev/null
  else
    # shellcheck disable=SC2086
    clickhouse-client ${CH_CONN} "$@"
  fi
}

ensure_watermark_() {
  ch --query "
CREATE TABLE IF NOT EXISTS default.inventory_wins_rollup_watermark
(
  day Date,
  rolled_at DateTime('UTC') DEFAULT now('UTC'),
  imps UInt64 DEFAULT 0
)
ENGINE = ReplacingMergeTree(rolled_at)
ORDER BY day
"
}

day_done_() {
  local day="$1"
  local n rc=0
  n="$(ch --query \
    "SELECT count() FROM default.inventory_wins_rollup_watermark FINAL
     WHERE day = toDate('${day}')" 2>/dev/null)" || rc=$?
  if [[ "${rc}" -ne 0 ]]; then
    echo "$(LOG_TS) watermark lookup failed for ${day}" >&2
    return 2
  fi
  [[ "${n}" != "0" ]]
}

roll_day_() {
  local day="$1"
  local rc=0 imps elapsed
  ensure_watermark_
  day_done_ "${day}" || rc=$?
  if [[ "${rc}" -eq 0 ]]; then
    echo "$(LOG_TS) skip ${day} (watermark)"
    return 0
  fi
  if [[ "${rc}" -eq 2 ]]; then
    exit 2
  fi

  # Never roll today; roll yesterday only after LAG_HOURS past UTC midnight.
  local too_fresh
  too_fresh="$(ch --query \
    "SELECT if(toDate('${day}') >= today(), 1,
            if(toDate('${day}') = yesterday() AND
               now('UTC') < toStartOfDay(today()) + INTERVAL ${LAG_HOURS} HOUR,
               1, 0))")"
  if [[ "${too_fresh}" == "1" ]]; then
    echo "$(LOG_TS) defer ${day} (lag ${LAG_HOURS}h / today)"
    return 0
  fi

  imps="$(ch --query \
    "SELECT count() FROM default.RImpression_recent WHERE event_date = toDate('${day}')")"
  echo "$(LOG_TS) roll wins ${day} imps_rows=${imps}"
  elapsed="$(date +%s)"
  ch --query "
INSERT INTO default.inventory_planning_daily
SELECT
  event_date,
  'planning' AS sample_tier,
  toFloat32(0.02) AS sample_rate,
  ifNull(toString(colo_id), '') AS ssp_id,
  multiIf(
    url LIKE 'http%', 'site',
    assumeNotNull(url) != '', 'app',
    'unknown'
  ) AS inventory_type,
  cast(
    multiIf(
      has(splitByChar('|', ifNull(geo_ch, '')), '3612040'), 'RU',
      '  '
    ) AS FixedString(2)
  ) AS country,
  '' AS region,
  ifNull(toString(device), '') AS device_type,
  '' AS os,
  '' AS ad_format,
  ifNull(cs.name, ifNull(toString(size_id), '')) AS size,
  ifNull(toString(publisher_id), '') AS publisher_id,
  domain(ifNull(url, '')) AS domain,
  '' AS app_bundle,
  ifNull(nullIf(ssp_tag_id, ''), ifNull(toString(tag_id), '')) AS tag_id,
  toUInt8(uid IS NOT NULL AND uid != '') AS user_known,
  '' AS deal_id,
  'RUB' AS bidfloor_cur,
  '' AS make,
  '' AS model,
  '' AS os_version,
  '' AS carrier,
  '' AS language,
  '' AS connection_type,
  '' AS api,
  '' AS auction_type,
  '' AS private_auction,
  '' AS instl,
  '' AS rewarded,
  '' AS skippable,
  '' AS video_placement,
  '' AS secure,
  '' AS has_device_id,
  sumState(toUInt64(0)) AS bid_requests_smpl,
  uniqCombined64State(cityHash64(ifNull(uid, ''))) AS uniq_users_smpl,
  sumState(toUInt64(1)) AS imps,
  sumState(toFloat64(ifNull(bid_floor, 0))) AS bidfloor_sum,
  sumState(toUInt64(if(toFloat64(ifNull(bid_floor, 0)) > 0, 1, 0))) AS bidfloor_cnt,
  quantilesTDigestState(0.01, 0.05, 0.5)(toFloat64(ifNull(bid_floor, 0))) AS bidfloor_q,
  sumState(toFloat64(ifNull(win_price, 0))) AS win_price_sum,
  sumState(toUInt64(if(toFloat64(ifNull(win_price, 0)) > 0, 1, 0))) AS win_cnt,
  sumState(toFloat64(ifNull(win_price, 0))) AS spend_sum,
  sumState(toUInt64(0)) AS sampled_rows
FROM default.RImpression_recent AS r
LEFT JOIN default.creativesize AS cs ON cs.size_id = toInt32(r.size_id)
WHERE event_date = toDate('${day}')
GROUP BY
  event_date,
  ssp_id,
  inventory_type,
  country,
  device_type,
  size,
  publisher_id,
  domain,
  tag_id,
  user_known
"
  ch --query \
    "INSERT INTO default.inventory_wins_rollup_watermark (day, imps)
     VALUES (toDate('${day}'), ${imps})"
  elapsed="$(( $(date +%s) - elapsed ))"
  echo "$(LOG_TS) done wins ${day} ${elapsed}s"
}

cmd_once_() {
  local day
  day="$(ch --query "SELECT toString(yesterday())")"
  roll_day_ "${day}"
}

cmd_backfill_() {
  local d="$1"
  local end="${2:-$1}"
  ensure_watermark_
  while true; do
    roll_day_ "${d}"
    if [[ "${d}" == "${end}" ]]; then
      break
    fi
    d="$(ch --query "SELECT toString(toDate('${d}') + 1)")"
  done
}

cmd_status_() {
  ensure_watermark_
  ch --query "
SELECT day, imps, rolled_at
FROM default.inventory_wins_rollup_watermark FINAL
ORDER BY day DESC
LIMIT 20
FORMAT PrettyCompact
"
  ch --query "
SELECT event_date,
  sumMerge(bid_requests_smpl) AS bid_smpl,
  sumMerge(imps) AS imps
FROM default.inventory_planning_daily
WHERE event_date >= today() - 10
GROUP BY event_date
ORDER BY event_date
FORMAT PrettyCompact
"
}

main_() {
  local cmd="${1:-}"
  mkdir -p "$(dirname "${LOCK_FILE}")"
  exec 9>"${LOCK_FILE}"
  if ! flock -n 9; then
    echo "$(LOG_TS) another wins rollup holds ${LOCK_FILE}" >&2
    exit 0
  fi
  case "${cmd}" in
    once|catchup-yesterday) cmd_once_ ;;
    backfill)
      shift
      if [[ $# -lt 1 ]]; then
        echo "Usage: $0 backfill YYYY-MM-DD [YYYY-MM-DD]" >&2
        exit 2
      fi
      cmd_backfill_ "$1" "${2:-$1}"
      ;;
    status) cmd_status_ ;;
    *)
      echo "Usage: $0 once|catchup-yesterday|backfill|status" >&2
      exit 2
      ;;
  esac
}

main_ "$@"
