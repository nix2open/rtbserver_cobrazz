-- MMP postback reporting tables (docs/MMP_POSTBACK_SPEC.md §10).
-- Target: ClickHouse click00 (default + stat).
-- Apply manually after review. Do not auto-run on farm.

-- ---------------------------------------------------------------------------
-- 1) Clicks we sent into MMP trackers
-- ---------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS default.mmp_clicks
(
  click_time DateTime('UTC'),
  click_date Date MATERIALIZED toDate(click_time),
  click_id String,
  request_id String DEFAULT '',
  cloud_id LowCardinality(String) DEFAULT '',
  adv_account_id UInt32 DEFAULT 0,
  campaign_id UInt32 DEFAULT 0,
  ccg_id UInt32 DEFAULT 0,
  cc_id UInt32 DEFAULT 0,
  tag_id UInt32 DEFAULT 0,
  colo_id UInt32 DEFAULT 0,
  source_id LowCardinality(String) DEFAULT '',
  uid String DEFAULT '',
  idfa String DEFAULT '',
  gaid String DEFAULT '',
  app_id String DEFAULT '',
  creative_id UInt32 DEFAULT 0
)
ENGINE = MergeTree
PARTITION BY toYYYYMM(click_date)
ORDER BY (click_date, cloud_id, click_id)
TTL click_date + INTERVAL 90 DAY DELETE
SETTINGS index_granularity = 8192;

-- ---------------------------------------------------------------------------
-- 2) Raw S2S events (canonical + join). One row per HTTP hit.
-- ---------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS default.mmp_events
(
  ingest_time DateTime64(3, 'UTC'),
  event_time DateTime64(3, 'UTC'),
  event_date Date MATERIALIZED toDate(event_time),
  install_time Nullable(DateTime64(3, 'UTC')),

  mmp_id UInt16,
  cloud_id LowCardinality(String),
  click_id String DEFAULT '',
  event_name LowCardinality(String),
  event_value String DEFAULT '',
  transaction_id String DEFAULT '',
  match_type LowCardinality(String) DEFAULT '',

  app_id String DEFAULT '',
  app_name String DEFAULT '',
  idfa String DEFAULT '',
  gaid String DEFAULT '',
  oaid String DEFAULT '',
  advertising_id String DEFAULT '',
  ip String DEFAULT '',
  os LowCardinality(String) DEFAULT '',
  lang LowCardinality(String) DEFAULT '',
  wifi LowCardinality(String) DEFAULT '',

  campaign_name String DEFAULT '',
  campaign_id_ext String DEFAULT '',
  site_id_ext String DEFAULT '',

  revenue Decimal(18, 6) DEFAULT 0,
  currency LowCardinality(String) DEFAULT '',

  is_impression_based UInt8 DEFAULT 0,
  is_attributed Int8 DEFAULT -1,
  is_organic UInt8 DEFAULT 0,
  is_retargeting UInt8 DEFAULT 0,
  is_rejected UInt8 DEFAULT 0,
  blocked_reason String DEFAULT '',
  blocked_sub_reason String DEFAULT '',
  blocked_reason_value String DEFAULT '',

  join_status LowCardinality(String) DEFAULT 'unmatched',
  -- matched | unmatched | expired | duplicate | filtered
  is_duplicate UInt8 DEFAULT 0,
  request_id String DEFAULT '',
  cc_id UInt32 DEFAULT 0,
  ccg_id UInt32 DEFAULT 0,
  campaign_id UInt32 DEFAULT 0,
  adv_account_id UInt32 DEFAULT 0,
  tag_id UInt32 DEFAULT 0,
  colo_id UInt32 DEFAULT 0,
  uid String DEFAULT '',
  click_time Nullable(DateTime('UTC')),
  action_id UInt32 DEFAULT 0,

  http_status UInt16 DEFAULT 204,
  connector_version UInt16 DEFAULT 1,
  raw_query String DEFAULT ''
)
ENGINE = MergeTree
PARTITION BY toYYYYMMDD(event_date)
ORDER BY (event_date, cloud_id, mmp_id, event_name, click_id, ingest_time)
TTL event_date + INTERVAL 180 DAY DELETE
SETTINGS index_granularity = 8192;

-- ---------------------------------------------------------------------------
-- 3) Hourly rollup for UI (SummingMergeTree, platform-style)
-- ---------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS stat.mmp_stats_hourly
(
  event_hour DateTime('UTC'),
  cloud_id LowCardinality(String),
  mmp_id UInt16,
  adv_account_id UInt32 DEFAULT 0,
  campaign_id UInt32 DEFAULT 0,
  ccg_id UInt32 DEFAULT 0,
  cc_id UInt32 DEFAULT 0,
  tag_id UInt32 DEFAULT 0,
  colo_id UInt32 DEFAULT 0,
  app_id String DEFAULT '',
  event_name LowCardinality(String),
  os LowCardinality(String) DEFAULT '',
  currency LowCardinality(String) DEFAULT '',
  join_status LowCardinality(String),
  is_organic UInt8 DEFAULT 0,
  is_rejected UInt8 DEFAULT 0,
  is_impression_based UInt8 DEFAULT 0,
  is_retargeting UInt8 DEFAULT 0,
  is_attributed Int8 DEFAULT -1,

  events UInt64 DEFAULT 0,
  installs UInt64 DEFAULT 0,
  matched_events UInt64 DEFAULT 0,
  unmatched_events UInt64 DEFAULT 0,
  filtered_events UInt64 DEFAULT 0,
  duplicate_events UInt64 DEFAULT 0,
  revenue Decimal(18, 6) DEFAULT 0
)
ENGINE = SummingMergeTree((
  events, installs, matched_events, unmatched_events,
  filtered_events, duplicate_events, revenue
))
PARTITION BY toYYYYMM(event_hour)
ORDER BY (
  event_hour, cloud_id, mmp_id, adv_account_id, campaign_id, ccg_id, cc_id,
  tag_id, colo_id, app_id, event_name, os, currency, join_status,
  is_organic, is_rejected, is_impression_based, is_retargeting, is_attributed
)
TTL toDate(event_hour) + INTERVAL 400 DAY DELETE
SETTINGS index_granularity = 8192;

CREATE MATERIALIZED VIEW IF NOT EXISTS stat.mmp_stats_hourly_mv
TO stat.mmp_stats_hourly
AS
SELECT
  toStartOfHour(event_time) AS event_hour,
  cloud_id,
  mmp_id,
  adv_account_id,
  campaign_id,
  ccg_id,
  cc_id,
  tag_id,
  colo_id,
  app_id,
  event_name,
  os,
  currency,
  join_status,
  is_organic,
  is_rejected,
  is_impression_based,
  is_retargeting,
  is_attributed,
  toUInt64(1) AS events,
  toUInt64(event_name IN ('install', 'af_install')) AS installs,
  toUInt64(join_status = 'matched') AS matched_events,
  toUInt64(join_status = 'unmatched') AS unmatched_events,
  toUInt64(join_status = 'filtered') AS filtered_events,
  toUInt64(join_status = 'duplicate' OR is_duplicate = 1) AS duplicate_events,
  revenue
FROM default.mmp_events;

-- ---------------------------------------------------------------------------
-- 4) Daily rollup for UI
-- ---------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS stat.mmp_stats_daily
(
  event_date Date,
  cloud_id LowCardinality(String),
  mmp_id UInt16,
  adv_account_id UInt32 DEFAULT 0,
  campaign_id UInt32 DEFAULT 0,
  ccg_id UInt32 DEFAULT 0,
  cc_id UInt32 DEFAULT 0,
  tag_id UInt32 DEFAULT 0,
  colo_id UInt32 DEFAULT 0,
  app_id String DEFAULT '',
  event_name LowCardinality(String),
  os LowCardinality(String) DEFAULT '',
  currency LowCardinality(String) DEFAULT '',
  join_status LowCardinality(String),
  is_organic UInt8 DEFAULT 0,
  is_rejected UInt8 DEFAULT 0,
  is_impression_based UInt8 DEFAULT 0,
  is_retargeting UInt8 DEFAULT 0,
  is_attributed Int8 DEFAULT -1,

  events UInt64 DEFAULT 0,
  installs UInt64 DEFAULT 0,
  matched_events UInt64 DEFAULT 0,
  unmatched_events UInt64 DEFAULT 0,
  filtered_events UInt64 DEFAULT 0,
  duplicate_events UInt64 DEFAULT 0,
  revenue Decimal(18, 6) DEFAULT 0
)
ENGINE = SummingMergeTree((
  events, installs, matched_events, unmatched_events,
  filtered_events, duplicate_events, revenue
))
PARTITION BY toYYYYMM(event_date)
ORDER BY (
  event_date, cloud_id, mmp_id, adv_account_id, campaign_id, ccg_id, cc_id,
  tag_id, colo_id, app_id, event_name, os, currency, join_status,
  is_organic, is_rejected, is_impression_based, is_retargeting, is_attributed
)
TTL event_date + INTERVAL 800 DAY DELETE
SETTINGS index_granularity = 8192;

CREATE MATERIALIZED VIEW IF NOT EXISTS stat.mmp_stats_daily_mv
TO stat.mmp_stats_daily
AS
SELECT
  toDate(event_time) AS event_date,
  cloud_id,
  mmp_id,
  adv_account_id,
  campaign_id,
  ccg_id,
  cc_id,
  tag_id,
  colo_id,
  app_id,
  event_name,
  os,
  currency,
  join_status,
  is_organic,
  is_rejected,
  is_impression_based,
  is_retargeting,
  is_attributed,
  toUInt64(1) AS events,
  toUInt64(event_name IN ('install', 'af_install')) AS installs,
  toUInt64(join_status = 'matched') AS matched_events,
  toUInt64(join_status = 'unmatched') AS unmatched_events,
  toUInt64(join_status = 'filtered') AS filtered_events,
  toUInt64(join_status = 'duplicate' OR is_duplicate = 1) AS duplicate_events,
  revenue
FROM default.mmp_events;

-- ---------------------------------------------------------------------------
-- 5) Reference queries (UI / smoke)
-- ---------------------------------------------------------------------------
-- Installs by day:
-- SELECT
--   event_date,
--   cloud_id,
--   mmp_id,
--   sum(installs) AS installs,
--   sum(matched_events) AS matched,
--   sum(revenue) AS revenue
-- FROM stat.mmp_stats_daily
-- WHERE event_date >= today() - 7
-- GROUP BY event_date, cloud_id, mmp_id
-- ORDER BY event_date, cloud_id, mmp_id;
--
-- Diagnostics unmatched:
-- SELECT event_time, mmp_id, cloud_id, event_name, click_id, app_id, join_status
-- FROM default.mmp_events
-- WHERE event_date = today() AND join_status != 'matched'
-- ORDER BY event_time DESC
-- LIMIT 100;
