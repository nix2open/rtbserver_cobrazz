# Target CPC / CPC arbitrage — rollout

Spec: [`CPC_BUYING_SPEC.md`](CPC_BUYING_SPEC.md).

## What landed (phase 1)

| Piece | Default | Notes |
|---|---|---|
| `CampaignManager/CPCBuying` XSD knobs | flags **off** | Absent element = Simple CPC |
| Bid-time guard (`adapt_cost` net) | off | `enable_cpc_arbitrage_guard` |
| BidCost LOW cell for `CR_CPC` | off with flags | same path as MAXBID when on |
| `CPCOptimizer` (eCPC feedback) | library + unit tests | Billing↔CM k plumbing next |
| Budget reserve / UI rate_type | deferred | WP3 / WP7 |

Commission UI/DB: **unchanged**. Guard always uses `campaign->click_sys_revenue` (= `adapt_cost(target_cpc, ccg_commission)`).

## Canary

1. Deploy binaries; leave `<CPCBuying>` absent or flags false → bit-identical CPM/CPC.
2. On canary (default `adfe103`): enable guard only:

```xml
<configuration:CPCBuying
  enable_cpc_arbitrage_guard="true"
  enable_target_cpc_controller="false"
  ctr_safety_factor="0.85"
  min_arbitrage_margin="0.10"
  cpc_bid_cap_mode="reject"
  cpc_use_bidcost_low="true"/>
```

3. Watch fill rate, margin after commissions, reject rate.
4. Then `enable_target_cpc_controller="true"` once Billing applies `CPCOptimizer` k to campaigns.

## Rollback

Remove `CPCBuying` or set both enable flags to `false`. No DB migration.

## Tests

`CPCBuyingTest`: commission parity CPC/CPM via `adapt_cost`, guard on net vs gross, flags-off eCPM legacy, optimizer catch-up.
