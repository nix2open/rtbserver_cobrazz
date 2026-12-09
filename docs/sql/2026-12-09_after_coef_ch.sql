-- after_coef: CPM before BidCost = pub_bid_cost * (1 + pub_cost_coef).
-- Wire after BidCost remains bid_price / actual_pub_payout.
-- Safe to apply before RIM release: column stays NULL/empty until uploader writes it.
--
-- Target: click00 / default
--   RImpression              AggregatingMergeTree
--   RImpression_recent       MergeTree
--   RImpression_recent_staging MergeTree

ALTER TABLE default.RImpression
  ADD COLUMN IF NOT EXISTS after_coef
    SimpleAggregateFunction(any, Nullable(Float64));

ALTER TABLE default.RImpression_recent
  ADD COLUMN IF NOT EXISTS after_coef Nullable(Float64);

ALTER TABLE default.RImpression_recent_staging
  ADD COLUMN IF NOT EXISTS after_coef Nullable(Float64);

-- Field mapping (with BidCost savings UI):
--   after_coef  = pub_bid_cost * (1 + pub_cost_coef)   -- before BidCost
--   bid_price   = wire after BidCost (Research bid_cost)
--   BidCost saved/overspend = Σ±(after_coef - bid_price)/1000 on imps
