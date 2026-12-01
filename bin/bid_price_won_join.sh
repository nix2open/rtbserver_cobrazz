#!/bin/bash
# Fast won labels for bid_price_events via thin BidPriceWin log.
#
# Primary: default.bid_price_wins (Track notice/imp).
# Optional fallback: default.RImpression (BID_PRICE_WON_USE_RIMPRESSION=1).
#
# Avoid Memory staging + DROP: prior ALTER mutations raced the DROP and stuck.
#
# won=1  → request_id found in wins (or RImpression fallback)
# won=0  → still missing after LOSS_GRACE_MINUTES (default 10)
# won=-1 → pending
set -euo pipefail

CH_CONN="${BID_PRICE_CH_CONN:--h click00}"
LOOKBACK_DAYS="${BID_PRICE_WON_LOOKBACK_DAYS:-2}"
LOSS_GRACE_MINUTES="${BID_PRICE_LOSS_GRACE_MINUTES:-10}"
USE_RIMPRESSION="${BID_PRICE_WON_USE_RIMPRESSION:-0}"

RIMPRESSION_SQL=""
if [[ "${USE_RIMPRESSION}" == "1" ]]; then
  RIMPRESSION_SQL=$(cat <<SQL
ALTER TABLE default.bid_price_events
UPDATE won = 1
WHERE won = -1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND request_id IN (
    SELECT request_id
    FROM default.RImpression
    WHERE timestamp >= now() - INTERVAL ${LOOKBACK_DAYS} DAY
  );
SQL
)
fi

clickhouse-client ${CH_CONN} --multiquery <<SQL
ALTER TABLE default.bid_price_events
UPDATE won = 1
WHERE won = -1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND request_id IN (
    SELECT request_id
    FROM default.bid_price_wins
    WHERE event_date >= today() - ${LOOKBACK_DAYS}
  );

${RIMPRESSION_SQL}

ALTER TABLE default.bid_price_events
UPDATE won = 0
WHERE won = -1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND event_time < now() - INTERVAL ${LOSS_GRACE_MINUTES} MINUTE;
SQL

echo "OK: bid_price_events won join via bid_price_wins lookback=${LOOKBACK_DAYS}d grace=${LOSS_GRACE_MINUTES}m rimpression=${USE_RIMPRESSION}"
