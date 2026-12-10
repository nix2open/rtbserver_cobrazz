#!/bin/bash
# won labels for bid_price_events.
#
# Canonical win = request_id present in default.RImpression (paid impression).
# BidPriceWin alone over-marks wins (nurl/track without RImpression) and
# inflates BidPrice «Сэкономили» (see buz 2026-12-09: ~53k vs ~2.2k real).
#
# won=1  → in RImpression
# won=0  → still missing after LOSS_GRACE_MINUTES
# won=-1 → pending
#
# Also demotes prior ghost won=1 (BidPriceWin-only) after CONFIRM_GRACE_MINUTES.
set -euo pipefail

CH_CONN="${BID_PRICE_CH_CONN:--h click00}"
LOOKBACK_DAYS="${BID_PRICE_WON_LOOKBACK_DAYS:-2}"
# RImpression often lags 15–30+ min; do not mark loss too early.
LOSS_GRACE_MINUTES="${BID_PRICE_LOSS_GRACE_MINUTES:-180}"
# How long a BidPriceWin-only won=1 may stay before demotion to 0.
CONFIRM_GRACE_MINUTES="${BID_PRICE_CONFIRM_GRACE_MINUTES:-180}"

clickhouse-client ${CH_CONN} --multiquery <<SQL
-- 1) Confirm wins from RImpression (authoritative).
ALTER TABLE default.bid_price_events
UPDATE won = 1
WHERE won IN (-1, 0)
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND request_id IN (
    SELECT request_id
    FROM default.RImpression
    WHERE timestamp >= now() - INTERVAL ${LOOKBACK_DAYS} DAY
  );

-- 2) Demote ghost wins: labeled won but never reached RImpression.
ALTER TABLE default.bid_price_events
UPDATE won = 0
WHERE won = 1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND event_time < now() - INTERVAL ${CONFIRM_GRACE_MINUTES} MINUTE
  AND request_id NOT IN (
    SELECT request_id
    FROM default.RImpression
    WHERE timestamp >= now() - INTERVAL ${LOOKBACK_DAYS} DAY
  );

-- 3) Pending → loss after grace without RImpression.
ALTER TABLE default.bid_price_events
UPDATE won = 0
WHERE won = -1
  AND event_date >= today() - ${LOOKBACK_DAYS}
  AND event_time < now() - INTERVAL ${LOSS_GRACE_MINUTES} MINUTE;
SQL

echo "OK: bid_price_events won via RImpression lookback=${LOOKBACK_DAYS}d loss_grace=${LOSS_GRACE_MINUTES}m confirm_grace=${CONFIRM_GRACE_MINUTES}m"
