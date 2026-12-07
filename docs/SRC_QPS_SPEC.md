# Per-src QPS admission (shaper) — инструкция для агента

**Дата:** 2026-12-07  
**Стек:** FE `BiddingFrontendCore::handle_request` → local token bucket → ops UI `src-qps-ui`  
**Идентификатор источника:** query `src` → `source_id`  
**Релиз FE:** только по `docs/RTB_RELEASE.md`. Canary: `adfe103`.  
**Семантика лимита:** QPS **на один FE-хост**. Farm ≈ host_limit × N.

---

## 1. Что это

Ранний admission control на входящих bidrequest: режет/пропускает трафик **до** body parse, worker queue и CMGR. Цель — не дать «плохому» `src` забить общий `max_pending_tasks` и вытеснить «хороший».

| Режим | Поведение |
|---|---|
| Нет `src_qps.json` / `enabled=false` / kill-switch | Admission **off** — поведение как до шейпера |
| `enabled=true` | Per-src token bucket `max_qps` + priority shed при перегрузке pending |

Ответ при deny: OpenRTB **204**, interrupt reason `MaxSrcQps` (как `MaxPendingTasks`).

---

## 2. Файлы на каждом FE

| Файл | Смысл |
|---|---|
| `/opt/foros/server/var/run/src_qps.disable` | Есть файл → admission off |
| `/opt/foros/server/etc/src_qps.json` | Лимиты; нет файла → off |
| `/opt/foros/server/bin/src_qps.json.example` | Образец |

Hot-reload по mtime (тот же timer path, что BidPrice). На hot path disk IO нет.

`src_qps.json`:

```json
{
  "enabled": true,
  "default_max_qps": 500,
  "default_priority": 0,
  "soft_pending_ratio": 0.7,
  "sources": {
    "good": { "max_qps": 2000, "priority": 10 },
    "bad":  { "max_qps": 100,  "priority": 0 }
  }
}
```

- `max_qps` — hard token bucket на **этот** FE. `0` = unlimited для этого source.
- Нет блока в `sources` → `default_max_qps` / `default_priority`.
- Нет `src` в query → ключ `_unknown`.
- `priority` — при `bid_task_count > soft_pending_ratio * max_pending_tasks` admit только если `priority > 0` (плюс свой `max_qps`).
- Burst ≈ 1 секунда (`max_qps` tokens).

---

## 3. Горячий путь

Вставка в `BiddingFrontendCore::handle_request` после извлечения `src` из query params, **до** `bid_task_count_` / `bid_workers_->post`:

1. `++rtb_src_qps_ingress_total{path,source}`
2. `try_admit(src, pending, max_pending)`
3. deny → `++limited`, 204 `MaxSrcQps`
4. admit → `++admitted`, дальше `process_coef` / pending как сейчас

`source` в метриках — извлечённый query `src`, не `metrics_source()` (до parse он `"unknown"`).

---

## 4. Prometheus

FE `:10277/metrics`. Старый funnel (`rtb_requests_*`) **не ломаем**.

| Metric | Смысл |
|---|---|
| `rtb_src_qps_ingress_total{path,source}` | Вход до шейпера |
| `rtb_src_qps_admitted_total{path,source}` | Выход после шейпера |
| `rtb_src_qps_limited_total{path,source}` | Отсечено шейпером |

Инвариант на host: `ingress = admitted + limited`.

QPS:

```promql
sum by (source) (rate(rtb_src_qps_ingress_total[1m]))
sum by (source) (rate(rtb_src_qps_admitted_total[1m]))
sum by (source) (rate(rtb_src_qps_limited_total[1m]))
```

Сырой входящий QPS смотреть по `rtb_src_qps_ingress_total`, не по `rtb_requests_total`.

---

## 5. Control plane

Сервис `services/src-qps-ui/` (клон bid-price-ui):

- Host: **adbe05** (fallback adbe00)
- Local mirror + SSH fan-out `src_qps.json` / kill-switch
- Scope: canary `adfe103` / all FE
- Live: scrape FE `:10277` rates ingress/admitted/limited

Опционально: `bin/src_qps_ctl.sh status|off|on|init-off`.

---

## 6. Чего не делаем

- Не Redis / global counter на hot path
- Не CampaignServer / FeConfig `Source` (рестарт)
- Не CMGR-side admission
- Не nginx rate-limit как primary
