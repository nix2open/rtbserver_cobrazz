# actual_pub_payout + tagpricelog (DB prep)

**Date:** 2026-12-04  
**Hosts:** `click00` (CH), `postdb00` / db `stat` (PG 9.4)

## Verification (code, before logging change)

`tags.cost_coef` is applied to the **outgoing SSP bid** (`pub_ecpm *= (1 + cost_coef)` in CampaignManager), but ResearchImpression logs:

- `bid_price` from `pub_bid_cost` **without** coef  
- `win_price` from pub revenue **after** `/= (1 + cost_coef)`

So the SSP-facing bid is not stored today. New column name: **`actual_pub_payout`**.

| Store | Unit | Formula (after RIM/LG release) |
|---|---|---|
| CH `RImpression*` | CPM (like `bid_price`) | `pub_bid_cost * (1 + pub_cost_coef)` → CPM |
| PG RSH / publisherstats | absolute amount (like `pub_amount`) | same product, not CPM |
| CH `RequestStatsHourly` | absolute `Decimal` (like `pub_amount`) | sum of absolute amounts |

## Applied on 2026-12-04 (schema only)

| Target | Result |
|---|---|
| `click00` `RImpression` / `_recent` / `_recent_staging` | `actual_pub_payout` added |
| `postdb00` `stat.requeststatshourly` (+ children) | `actual_pub_payout`, `actual_pub_payout_global` |
| `stat.requeststatsdailycountry` / `requeststatsdailyisp` | same |
| `stat.publisherstatsdaily` / `dailycountry` / `total` | same |
| `public.tagpricelog` | created, trigger on `tags.cost_coef`, seeded **9875** rows |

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
