-- Roll sampled bid events into inventory_planning_daily (planning tier).
-- Prefer the idempotent hourly job: bin/inventory_events_to_planning.sh
-- (watermarked; safe to re-run). Manual full-day INSERT below doubles
-- metrics if the day was already rolled — use only for one-shot backfill
-- of an empty day.
-- Usage: clickhouse-client --param_day='2026-11-24' < this file
--   or set day inline.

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
  sumState(toUInt64(1)) AS bid_requests_smpl,
  uniqCombined64State(uid_hash) AS uniq_users_smpl,
  sumState(toUInt64(0)) AS imps,
  sumState(toFloat64(if(bidfloor > 0, bidfloor, 0))) AS bidfloor_sum,
  sumState(toUInt64(if(bidfloor > 0, 1, 0))) AS bidfloor_cnt,
  quantilesTDigestState(0.01, 0.05, 0.5)(toFloat64(if(bidfloor > 0, bidfloor, 0))) AS bidfloor_q,
  sumState(toFloat64(0)) AS win_price_sum,
  sumState(toUInt64(0)) AS win_cnt,
  sumState(toFloat64(0)) AS spend_sum,
  sumState(toUInt64(1)) AS sampled_rows
FROM default.inventory_events_sample
WHERE event_date = {day:Date}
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
  bidfloor_cur;

-- DO NOT treat the block below as L0 control (§5.2.4).
-- Extrapolated sample ≠ 100% control; drift checks would be circular.
-- Keep for ops visibility only; real control needs FE L0 counters / full_audit.
-- INSERT INTO default.inventory_control_daily
-- SELECT
--   event_date,
--   ssp_id,
--   inventory_type,
--   country,
--   ad_format,
--   toUInt64(count() / greatest(any(sample_rate), 0.000001)) AS bid_requests,
--   uniqCombined64State(uid_hash) AS uniq_users
-- FROM default.inventory_events_sample
-- WHERE event_date = {day:Date}
-- GROUP BY event_date, ssp_id, inventory_type, country, ad_format;
