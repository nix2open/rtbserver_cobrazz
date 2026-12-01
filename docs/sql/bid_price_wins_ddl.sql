-- Thin bid-price win signals from Track (docs/BID_PRICE_SPEC.md §7.1).
-- TTL 60 days. Keep rows narrow: CH load stays low vs RImpression.
CREATE TABLE IF NOT EXISTS default.bid_price_wins
(
  event_time DateTime('UTC'),
  event_date Date MATERIALIZED toDate(event_time),
  request_id String,
  source_id LowCardinality(String) DEFAULT '',
  win_price Float64 DEFAULT 0,
  engine_version UInt16 DEFAULT 0
)
ENGINE = MergeTree
PARTITION BY toYYYYMMDD(event_date)
ORDER BY (event_date, request_id)
TTL event_date + INTERVAL 60 DAY DELETE
SETTINGS index_granularity = 8192;
