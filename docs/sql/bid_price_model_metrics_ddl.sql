-- Bid-price model training / holdout quality (Grafana + ops).
CREATE TABLE IF NOT EXISTS default.bid_price_model_metrics
(
  event_time DateTime,
  model_version String,
  source_id String,
  rows UInt64,
  positives UInt64,
  auc Float64,
  logloss Float64,
  brier Float64,
  pos_rate Float64,
  shade_share Float64,
  mean_rel_shade Float64,
  gate_ok UInt8,
  installed UInt8,
  details String
)
ENGINE = MergeTree
ORDER BY (event_time, source_id)
TTL toDate(event_time) + INTERVAL 180 DAY DELETE;
