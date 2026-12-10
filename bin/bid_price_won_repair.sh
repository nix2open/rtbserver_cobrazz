#!/bin/bash
# One-shot / periodic repair: demote ghost won=1 (not in RImpression).
# Safe to re-run. Does not mark pending (-1).
set -euo pipefail

CH_CONN="${BID_PRICE_CH_CONN:--h click00}"
LOOKBACK_DAYS="${BID_PRICE_WON_REPAIR_LOOKBACK_DAYS:-14}"

clickhouse-client ${CH_CONN} --multiquery <<SQL
ALTER TABLE default.bid_price_events
UPDATE won = 0
WHERE won = 1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND request_id NOT IN (
    SELECT request_id
    FROM default.RImpression
    WHERE timestamp >= now() - INTERVAL ${LOOKBACK_DAYS} DAY
  );
SQL

echo "OK: demoted ghost won=1 not in RImpression lookback=${LOOKBACK_DAYS}d"
