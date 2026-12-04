-- actual_pub_payout: SSP-facing bid (pub_bid_cost * (1 + cost_coef)), CPM units
-- like bid_price / win_price. Populated by ResearchImpression after RIM release.
-- Safe to apply before code: column stays NULL until uploader writes it.
--
-- Target: click00 / default
--   RImpression              AggregatingMergeTree
--   RImpression_recent       MergeTree
--   RImpression_recent_staging MergeTree

ALTER TABLE default.RImpression
  ADD COLUMN IF NOT EXISTS actual_pub_payout
    SimpleAggregateFunction(any, Nullable(Float64));

ALTER TABLE default.RImpression_recent
  ADD COLUMN IF NOT EXISTS actual_pub_payout Nullable(Float64);

ALTER TABLE default.RImpression_recent_staging
  ADD COLUMN IF NOT EXISTS actual_pub_payout Nullable(Float64);

-- RequestStatsHourly (LogGeneralizer CH dual-write) may not exist yet on click00.
-- When present, add absolute amount in publisher currency (same scale as pub_amount):
--   ALTER TABLE default.RequestStatsHourly
--     ADD COLUMN IF NOT EXISTS actual_pub_payout Decimal(38, 8);
