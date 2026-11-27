-- Deactivate behavioral channels that target via poadgeop* coordinate keywords.
-- Prevents a sudden hit/recalc spike when bid-path starts emitting these keywords again.
--
-- Applied on postdb00/stat as oix on 2026-11-27:
--   11881 channels with poadgeop* triggers
--   11880 active channels set status='I' (incl. 3801571)

BEGIN;

CREATE TEMP TABLE tmp_poadgeo_channels ON COMMIT DROP AS
SELECT DISTINCT ct.channel_id
FROM channeltrigger ct
JOIN triggers t ON t.trigger_id = ct.trigger_id
WHERE t.normalized_trigger LIKE 'poadgeop%';

UPDATE channel c
SET
  status = 'I',
  status_change_date = now(),
  last_updated = now()
FROM tmp_poadgeo_channels t
WHERE c.channel_id = t.channel_id
  AND c.status = 'A';

-- Optional verify:
-- SELECT count(*) FILTER (WHERE c.status = 'A') AS still_active,
--        count(*) FILTER (WHERE c.status = 'I') AS inactive_now
-- FROM channel c
-- JOIN tmp_poadgeo_channels t USING (channel_id);

COMMIT;
