-- CH-native rebuild helpers for RSH rollup vitrines.
--
-- Prefer scripts/stats/sync_rsh_rollups_pg_to_ch.sh for full parity:
-- PG merger joins billing.invoicedatastage and enriches campaign/ccg/creative
-- dims that public requeststatshourly does not store (no adv_sdate/campaign_id/
-- ccg_id/creative_id on the raw RSH parent).
--
-- Use these statements only for metrics-only approximations after
-- stat.requeststatshourly is populated in ClickHouse, or after you add
-- dimension dictionaries equivalent to the PG reconcile path
-- (see scripts/stats/reconcile_ccgstatsdaily.sql).

-- ---------------------------------------------------------------------------
-- historyctrstatshourly — pure RSH aggregate (safe if RSH has ccg_rate_id)
-- Requires a ccg_rate_id → (ccg_id, ctr_reset_id) dictionary; placeholder
-- below assumes those columns exist on an enriched RSH mirror.
-- ---------------------------------------------------------------------------
/*
ALTER TABLE stat.historyctrstatshourly DELETE WHERE toDate(sdate) = toDate('{day}');

INSERT INTO stat.historyctrstatshourly (sdate, ccg_id, ctr_reset_id, imps, clicks, actions)
SELECT
  toStartOfHour(stimestamp) AS sdate,
  ccg_id,
  ctr_reset_id,
  sum(imps), sum(clicks), sum(actions)
FROM stat.requeststatshourly
WHERE toDate(stimestamp) = toDate('{day}') AND test = 0
GROUP BY sdate, ccg_id, ctr_reset_id;
*/

-- ---------------------------------------------------------------------------
-- publisherstatsdaily — needs pub_sdate on RSH (present on enriched tmp only).
-- Mirror from PG instead until CH RSH carries pub_sdate / site_rate_id / …
-- ---------------------------------------------------------------------------
