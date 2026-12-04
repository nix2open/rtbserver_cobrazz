# Панели задержек для дашборда Bidder

Черновик панелей: [`bidder-latency-panels.json`](bidder-latency-panels.json).  
Экспорта живого Bidder в репо нет — панели переносятся в существующий дашборд вручную.

После релиза ветки `feat/bid-processing-latency-metrics` на FE/CM в `/metrics` появляются histogram’ы — см. PromQL ниже.

## Как дописать в Bidder

1. Grafana → **Dashboards → Import** → загрузить `bidder-latency-panels.json`.
2. Открыть **Bidder** → Edit → row **«Задержки обработки»** → скопировать панели.
3. Подставить переменные Bidder (`$instance` / `$path` / `host` при необходимости).
4. Datasource UID: `PBFA97CFB590B2093` (как в `baseline-services.json`).

## Метрики после релиза (histogram)

| Метрика | Labels | Смысл |
|---|---|---|
| `rtb_processing_seconds_*` | `outcome=bid\|nobid\|timeout` | E2E bidrequest→response, p50/p95/p99 |
| `rtb_stage_seconds_*` | `stage=...` | этапы FE + `ctr` / `auction` / `response` |

Stages: `user_resolving`, `trigger_match`, `history_match`, `campaign_selection`,
`history_post_match`, `response`, `ctr`, `auction`.

### PromQL (перцентили)

```promql
histogram_quantile(0.50,
  sum by (le, outcome) (rate(rtb_processing_seconds_bucket{instance=~"$instance"}[$__rate_interval])))
histogram_quantile(0.95,
  sum by (le, outcome) (rate(rtb_processing_seconds_bucket{instance=~"$instance"}[$__rate_interval])))
histogram_quantile(0.99,
  sum by (le, outcome) (rate(rtb_processing_seconds_bucket{instance=~"$instance"}[$__rate_interval])))

histogram_quantile(0.95,
  sum by (le, stage) (rate(rtb_stage_seconds_bucket{
    instance=~"$instance",
    stage=~"history_match|auction|ctr|response|campaign_selection"
  }[$__rate_interval])))
```

Legacy avg-панели (`rtb_request_*_total_time`) остаются для совместимости.

## Единицы

| Метрика | Единица |
|---|---|
| `rtb_processing_seconds_*` / `rtb_stage_seconds_*` | секунды (le / _sum) |
| `rtb_request_*_total_time` | секунды (накопительная сумма) |
| `rtb_request_time_counter` | микросекунды |
| gRPC `*_wait_time` | микросекунды |
