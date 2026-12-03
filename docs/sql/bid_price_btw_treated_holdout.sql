-- btw margin: treated vs holdout WR / shade / savings.
-- Stop criterion after unlocking deeper shade:
--   wr_treated / wr_holdout >= 0.95 (relative drop <= 5%).
-- Prefer event_time window after the config change (+ grace for won labels).

SELECT
  bucket,
  count() AS bids,
  avg(won = 1) AS wr,
  avg(sent_price / original_price) AS avg_sent_over_orig,
  avgIf((original_price - sent_price) / original_price, sent_price < original_price) AS mean_rel_shade,
  countIf(reason = 'shaded') AS shaded_n,
  countIf(reason = 'kept') AS kept_n,
  countIf(reason = 'holdout') AS holdout_n,
  countIf(reason = 'no_model') AS no_model_n,
  sumIf(original_price - sent_price, bucket = 'treated' AND won = 1 AND sent_price < original_price) AS saved_on_wins
FROM default.bid_price_events
WHERE source_id = 'btw'
  AND at = 1
  AND event_time >= now() - INTERVAL 12 HOUR
  AND event_time < now() - INTERVAL 3 HOUR
  AND won IN (0, 1)
  AND original_price > 0
GROUP BY bucket
ORDER BY bucket;

-- Relative WR check (single row).
SELECT
  sumIf(won = 1, bucket = 'treated') / nullIf(countIf(bucket = 'treated'), 0) AS wr_treated,
  sumIf(won = 1, bucket = 'holdout') / nullIf(countIf(bucket = 'holdout'), 0) AS wr_holdout,
  (
    sumIf(won = 1, bucket = 'treated') / nullIf(countIf(bucket = 'treated'), 0)
  ) / nullIf(
    sumIf(won = 1, bucket = 'holdout') / nullIf(countIf(bucket = 'holdout'), 0),
    0
  ) AS wr_ratio,
  if(
    (
      sumIf(won = 1, bucket = 'treated') / nullIf(countIf(bucket = 'treated'), 0)
    ) / nullIf(
      sumIf(won = 1, bucket = 'holdout') / nullIf(countIf(bucket = 'holdout'), 0),
      0
    ) >= 0.95,
    'OK',
    'FAIL'
  ) AS stop_criterion
FROM default.bid_price_events
WHERE source_id = 'btw'
  AND at = 1
  AND event_time >= now() - INTERVAL 12 HOUR
  AND event_time < now() - INTERVAL 3 HOUR
  AND won IN (0, 1)
  AND original_price > 0;
