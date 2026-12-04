-- actual_pub_payout on RSH / publisher rollups (Postgres 9.4).
-- Meaning: SSP-facing pub payout amount = pub_bid_cost * (1 + tags.cost_coef),
-- absolute money (same scale as pub_amount), not CPM.
--
-- Apply on postdb00 / database stat as oix or postgres.
-- Nullable only: existing saverequeststatshourly / csvlistener keep working;
-- values stay NULL until LG/RIM release writes the metric and DML is updated.
--
-- No plain requeststatsdaily table: daily surfaces are
-- requeststatsdailycountry + requeststatsdailyisp (+ publisherstats*).
-- Inheritance: ALTER on parent adds the column to all children.

SET lock_timeout = '30s';
SET statement_timeout = '0';

ALTER TABLE stat.requeststatshourly
  ADD COLUMN actual_pub_payout numeric;
ALTER TABLE stat.requeststatshourly
  ADD COLUMN actual_pub_payout_global numeric;

ALTER TABLE stat.requeststatsdailycountry
  ADD COLUMN actual_pub_payout numeric;
ALTER TABLE stat.requeststatsdailycountry
  ADD COLUMN actual_pub_payout_global numeric;

ALTER TABLE stat.requeststatsdailyisp
  ADD COLUMN actual_pub_payout numeric;
ALTER TABLE stat.requeststatsdailyisp
  ADD COLUMN actual_pub_payout_global numeric;

ALTER TABLE stat.publisherstatsdaily
  ADD COLUMN actual_pub_payout numeric;
ALTER TABLE stat.publisherstatsdaily
  ADD COLUMN actual_pub_payout_global numeric;

ALTER TABLE stat.publisherstatsdailycountry
  ADD COLUMN actual_pub_payout numeric;
ALTER TABLE stat.publisherstatsdailycountry
  ADD COLUMN actual_pub_payout_global numeric;

ALTER TABLE stat.publisherstatstotal
  ADD COLUMN actual_pub_payout numeric;
ALTER TABLE stat.publisherstatstotal
  ADD COLUMN actual_pub_payout_global numeric;
