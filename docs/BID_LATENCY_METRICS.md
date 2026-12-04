# Bid processing latency metrics

Branch: `feat/bid-processing-latency-metrics`.

Exported on FE `http://127.0.0.1:10277/metrics` (no sampling — atomic histogram observe).

## Metrics

### E2E: `rtb_processing_seconds_{bucket,sum,count}`

| Label `outcome` | When |
|---|---|
| `bid` | HTTP 200 bid response |
| `nobid` | HTTP 204 (not timeout) |
| `timeout` | interrupt / max bid time |

Grafana: `histogram_quantile(0.99, sum by (le, outcome) (rate(rtb_processing_seconds_bucket[1m])))`.

### Stages: `rtb_stage_seconds_{bucket,sum,count}`

| `stage` | Meaning |
|---|---|
| `user_resolving` | UserBind |
| `trigger_match` | ChannelServer |
| `history_match` | RIM / UserInfoManager history |
| `campaign_selection` | whole CampaignManager RPC on FE |
| `history_post_match` | freq-caps update |
| `response` | fill + write bid/nobid body |
| `ctr` | CTR predict inside CM (`get_ctr`) |
| `auction` | CM `select_campaigns` wall minus CTR |

`ctr` / `auction` come from CM via proto fields `RequestCreativeResult.ctr_time` / `auction_time`.

## Release notes

1. Build regenerates `CampaignManagerGrpc` protobuf (new fields 4–5).
2. Deploy FE + CampaignManager together (proto wire compatible: new fields optional).
3. Canary: curl `/metrics` for `rtb_processing_seconds_bucket` and `rtb_stage_seconds_bucket`.
4. Import / merge panels from `monitoring/grafana/bidder-latency-panels.json`.

Retention 60d is a Prometheus server setting (`--storage.tsdb.retention.time=60d`), not FE code.
