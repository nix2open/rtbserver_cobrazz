-- DML follow-up for actual_pub_payout (apply WITH the RIM/LG code release).
-- Columns already exist (nullable) from 2026-12-04_actual_pub_payout_pg.sql.
--
-- Target: postdb00 / database stat / PG 9.4
-- Updates:
--   1) statdml._create_rshtmp — temp table columns
--   2) statdml.saverequeststatshourly — map CSV stage → tmp (+ global via rate)
--   3) statdml._propagate_rshtmp_data — roll into requeststatshourly / publisherstats*
--
-- NOTE: full function bodies are large. This script patches by recreating the
-- helpers with the minimal required deltas. Review on postdb00 before apply:
--   SELECT pg_get_functiondef('statdml._create_rshtmp'::regproc);

SET lock_timeout = '30s';
SET statement_timeout = '0';

-- ---------------------------------------------------------------------------
-- 1. _create_rshtmp: add actual_pub_payout columns next to pub_amount*
-- ---------------------------------------------------------------------------
CREATE OR REPLACE FUNCTION statdml._create_rshtmp()
 RETURNS void
 LANGUAGE plpgsql
AS $function$
begin
  raise info 'statdml._create_rshtmp: start';
  create temporary table requeststatshourly_tmp (
    stimestamp                  timestamp not null,
    sdate                       date not null,
    hour                        smallint not null,
    adv_sdate                   date,
    pub_sdate                   date not null,
    isp_sdate                   date not null,
    pub_country_code            varchar(2) not null,
    country_sdate               date not null,
    country_hour                smallint not null,
    adv_country_code            varchar(2),
    adv_account_id              int not null,
    campaign_id                 int not null,
    ccg_id                      int not null,
    ccg_rate_id                 int not null,
    ccg_rate_type               char(3),
    cc_id                       int not null,
    creative_id                 int,
    size_id                     int,
    isp_account_id              int not null,
    colo_id                     int not null,
    colo_rate_id                int not null,
    currency_exchange_id        int not null,
    pub_account_id              int not null,
    site_id                     int,
    tag_id                      int not null,
    site_rate_id                int not null,
    tag_pricing_id              int,
    hid_profile                 boolean not null,
    test                        boolean not null,
    fraud_correction            boolean not null,
    walled_garden               boolean not null,
    user_status                 char(1) not null,
    country_code                varchar(2) not null,
    num_shown                   smallint not null,
    position                    smallint not null,
    device_channel_id           bigint not null,
    geo_channel_id              bigint not null,
    ctr_reset_id                int not null,
    imps                        bigint not null,
    requests                    bigint not null,
    clicks                      bigint not null,
    actions                     bigint not null,
    adv_amount                  numeric not null,
    adv_amount_pub              numeric not null,
    adv_amount_isp              numeric not null,
    adv_amount_global           numeric not null,
    pub_amount                  numeric not null,
    pub_amount_global           numeric not null,
    pub_amount_adv              numeric not null,
    pub_amount_isp              numeric not null,
    actual_pub_payout           numeric not null default 0,
    actual_pub_payout_global    numeric not null default 0,
    isp_amount                  numeric not null,
    isp_amount_adv              numeric not null,
    isp_amount_pub              numeric not null,
    isp_amount_global           numeric not null,
    adv_comm_amount             numeric not null,
    adv_comm_amount_pub         numeric not null,
    adv_comm_amount_isp         numeric not null,
    pub_comm_amount             numeric not null,
    pub_comm_amount_adv         numeric not null,
    pub_comm_amount_isp         numeric not null,
    adv_comm_amount_global      numeric not null,
    pub_comm_amount_global      numeric not null,
    adv_invoice_comm_amount     numeric not null,
    passbacks                   bigint not null,
    pot_adv_amount              numeric not null,
    pot_adv_invoice_comm_amount numeric not null,
    pot_pub_amount_adv          numeric not null,
    pot_isp_amount_adv          numeric not null,
    invalid_imps                numeric not null,
    invalid_requests            numeric not null,
    invalid_clicks              numeric not null,
    slot_imps                   numeric not null
  ) on commit drop;
  raise info 'statdml._create_rshtmp: done';
end;
$function$;

-- ---------------------------------------------------------------------------
-- 2–3. saverequeststatshourly / _propagate_rshtmp_data
-- ---------------------------------------------------------------------------
-- Do NOT blindly replace these from git: they are customized on postdb00.
-- After LG starts writing actual_pub_payout in RequestStatsHourly CSV:
--
-- In saverequeststatshourly (populate requeststatshourly_tmp):
--   * add to INSERT column list after pub_amount_isp:
--       actual_pub_payout, actual_pub_payout_global,
--   * add to SELECT:
--       coalesce(stg.actual_pub_payout, 0) actual_pub_payout,
--       coalesce(stg.actual_pub_payout / pubcer.rate, 0) actual_pub_payout_global,
--     Guard with l_stg_cols like size_id if rolling out before CSV has the column:
--       exists (... attname = 'actual_pub_payout')
--
-- In _propagate_rshtmp_data:
--   * for requeststatshourly / requeststatsdailycountry / requeststatsdailyisp
--     metric arrays that include pub_amount, also include
--     actual_pub_payout, actual_pub_payout_global
--   * for publisherstatsdaily / publisherstatsdailycountry / publisherstatstotal*
--     SELECTs that sum(pub_amount), also sum(actual_pub_payout) and
--     sum(actual_pub_payout_global); extend store_aggregated_data metric arrays.
--
-- Recommended apply order with the code release:
--   1. Deploy LG/RIM that emit actual_pub_payout
--   2. Patch saverequeststatshourly (stage → tmp)
--   3. Patch _propagate_rshtmp_data (tmp → rollups)
--   4. Restart LogGeneralizer / csvlistener as usual
