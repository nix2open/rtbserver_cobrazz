#!/bin/bash
# Offline won labels for bid_price_events.
#
# Source of truth for impressions: default.RImpression (not RImpression_recent).
# RImpression often lags 15–30+ minutes behind the bid; this job is for model
# labels and delayed UI cards, not a live win-rate signal.
#
# won=1  → request_id found in RImpression
# won=0  → still missing after LOSS_GRACE_HOURS (default 3h)
# won=-1 → pending (too fresh or join not run yet)
set -euo pipefail

CH_CONN="${BID_PRICE_CH_CONN:--h click00}"
LOOKBACK_DAYS="${BID_PRICE_WON_LOOKBACK_DAYS:-2}"
LOSS_GRACE_HOURS="${BID_PRICE_LOSS_GRACE_HOURS:-3}"

clickhouse-client ${CH_CONN} --multiquery <<SQL
CREATE TABLE IF NOT EXISTS default.bid_price_won_staging
(
  request_id String
) ENGINE = Memory;

TRUNCATE TABLE default.bid_price_won_staging;

INSERT INTO default.bid_price_won_staging
SELECT DISTINCT b.request_id
FROM default.bid_price_events AS b
INNER JOIN default.RImpression AS r
  ON b.request_id = r.request_id
WHERE b.won = -1
  AND b.event_date >= today() - ${LOOKBACK_DAYS};

ALTER TABLE default.bid_price_events
UPDATE won = 1
WHERE won = -1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND request_id IN (SELECT request_id FROM default.bid_price_won_staging);

ALTER TABLE default.bid_price_events
UPDATE won = 0
WHERE won = -1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND event_time < now() - INTERVAL ${LOSS_GRACE_HOURS} HOUR;

DROP TABLE IF EXISTS default.bid_price_won_staging;
SQL

echo "OK: bid_price_events won join via RImpression lookback=${LOOKBACK_DAYS}d grace=${LOSS_GRACE_HOURS}h"
