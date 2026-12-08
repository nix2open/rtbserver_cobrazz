# actual_pub_payout + tagpricelog (DB prep)

**Date:** 2026-12-04  
**Hosts:** `click00` (CH), `postdb00` / db `stat` (PG 9.4)

## Field mapping (block scheme)

Pipeline: `pub_payout → ×(1+cost_coef) → BidCost decides → floor → wire`.

| Concept | Meaning | Field |
|---|---|---|
| **pub_payout** | campaign bid before coef and BidCost | `Request.ecpm` / RIM `pub_bid_cost` |
| **wire** | final SSP bid after coef→BidCost→floor | `actual_pub_payout`; BidCostStat `bid_cost` |
| **BidCost train** | amount BidCost decided (**wire** scale, with coef) | RIM `bid_cost` = logged `pub_rev+pub_comm` |

`actual_pub_payout` is **not** `pub_bid_cost × (1+coef)` once `pub_bid_cost` means pub_payout.
After impression strip: `(pub_revenue.impression + pub_comm_revenue.impression) × (1+pub_cost_coef)`.

BidCost sees `after_coef` and BidCostStat logs the same wire scale (no `/(1+coef)`).

| Store | Unit | Formula |
|---|---|---|
| CH `RImpression*` | CPM (like `bid_price`) | wire unstrip → CPM; `bid_cost` CPM from RIM wire `bid_cost` |
| PG RSH / publisherstats | absolute amount (like `pub_amount`) | wire unstrip, not CPM |
| CH `RequestStatsHourly` | absolute `Decimal` (like `pub_amount`) | sum of absolute amounts |

## Applied on 2026-12-04 (schema only)

| Target | Result |
|---|---|
| `click00` `RImpression` / `_recent` / `_recent_staging` | `actual_pub_payout` added |
| `postdb00` `stat.requeststatshourly` (+ children) | `actual_pub_payout`, `actual_pub_payout_global` |
| `stat.requeststatsdailycountry` / `requeststatsdailyisp` | same |
| `stat.publisherstatsdaily` / `dailycountry` / `total` | same |
| `public.tagpricelog` | created, trigger on `tags.cost_coef`, seeded **9875** rows; `GRANT INSERT` to role `ui` (needed because trigger is not `SECURITY DEFINER`) |

SQL sources:

- [2026-12-04_actual_pub_payout_ch.sql](2026-12-04_actual_pub_payout_ch.sql)  
- [2026-12-04_actual_pub_payout_pg.sql](2026-12-04_actual_pub_payout_pg.sql)  
- [2026-12-04_tagpricelog.sql](2026-12-04_tagpricelog.sql)

Columns are **nullable**. Existing csvlistener / `saverequeststatshourly` keep working; values stay NULL until the code release updates CreativeStat CSV + DML (`_create_rshtmp` / propagate).

Trigger smoke-test (rolled back): UPDATE of `cost_coef` inserts a `tagpricelog` row; unchanged value does not.

## Code branch: `feat/actual-pub-payout`

Implements logging + CSV/CH adapters. Apply PG DML with the same release:

- ResearchImpression → `actual_pub_payout` CPM in RImpression CSV/CH  
- CreativeStat 3.6 → absolute `actual_pub_payout` in RequestStatsHourly CSV  
- [2026-12-04_actual_pub_payout_pg_dml.sql](2026-12-04_actual_pub_payout_pg_dml.sql) — `_create_rshtmp` ready; propagate/save patches documented for postdb00
