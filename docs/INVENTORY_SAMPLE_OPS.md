# InventorySample — ops (без пересборки)

Управление сбором bid-сэмпла для inventory planning. Работает через файлы, которые
`BiddingFrontendLogger` читает на каждом flush (~period Geo, обычно ~10s).
**Рестарт FCGIRtbServer / пересборка RPM не нужны.**

Требуется бинарь **≥ ssv684** (kill-switch + отдельный `InventorySample.ram`).

## Безопасность FE (обязательно)

Сбор **не блокирует** bid-path: gate + hash до сборки строки; disable/rate/disk
читаются только на flush (~Geo period), на hot path — atomics.

| Защита | Поведение |
|---|---|
| Kill-switch | `inventory_sample_ctl.sh off` |
| Hard max rate | по умолчанию clamp **≤ 0.05**; выше — `allow-high on` |
| Disk pressure | auto-pause если free &lt; 256MiB на out dir (WARNING ≤1/мин) |
| Отдельный out | `InventorySample.ram`, не `Geo.ram` |
| Service logs | ошибки sample/geo/flush throttled ≤1 WARNING / 60s |

```bash
inventory_sample_ctl.sh allow-high on    # только для deep_dive/full_audit
inventory_sample_ctl.sh rate 0.10
inventory_sample_ctl.sh allow-high off   # снова clamp 0.05
```

## Команда

Скрипт: `/opt/foros/server/bin/inventory_sample_ctl.sh`  
(в репо: `bin/inventory_sample_ctl.sh`)

```bash
# на FE (root)
inventory_sample_ctl.sh status          # disable/rate/хвост файлов
inventory_sample_ctl.sh off             # остановить сбор
inventory_sample_ctl.sh on              # снова включить
inventory_sample_ctl.sh rate 0.02       # целевой sample rate
inventory_sample_ctl.sh rate 0          # = не сэмплировать
inventory_sample_ctl.sh purge           # удалить хвост CSV (RAM + legacy Geo)
inventory_sample_ctl.sh space           # df / du по RAM FS и out-dir
```

С ноутбука на canary:

```bash
ssh -i ~/kk1 -o IdentitiesOnly=yes root@adfe103 \
  /opt/foros/server/bin/inventory_sample_ctl.sh off
```

## Что меняется под капотом

| Действие | Файл | Эффект |
|---|---|---|
| `off` | `touch /opt/foros/server/var/run/inventory_sample.disable` | сбор стоп |
| `on` | `rm` этого файла | сбор снова |
| `rate X` | `/opt/foros/server/etc/inventory_sample.rate` (одно float 0..1) | override rate; `0` = off |
| нет rate-файла | — | default из бинаря (сейчас `0.02`) |

## Если забивается место на FE (RAM FS)

Out идёт в **отдельный** каталог, не в `Geo.ram`:

`/opt/foros/server/var/log/FCGIRtbServer/Out/InventorySample.ram`  
→ `/dev/rtbserver_ram_fs/log/FCGIRtbServer/Out/InventorySample`

Порядок при аварии (место кончается / SyncLogs отстаёт):

1. **Сразу выключить сбор** — `inventory_sample_ctl.sh off`  
   (до ssv684: `touch /tmp/inventory_sample_cleanup_stop` не останавливает запись;
   только cleaner или рестарт со старым бинарём не поможет — нужен disable из ssv684
   либо `purge` в цикле).
2. **Сбросить хвост** — `inventory_sample_ctl.sh purge`
3. Проверить `space` / `df -h /dev/rtbserver_ram_fs`
4. Если SyncLogs/uploader на `adbe00` не забирают файлы — чинить доставку, не поднимать rate
5. После разгрузки — `on` и при необходимости `rate 0.01` / `0.02`

Пока canary на **ssv683** (баг ~100% + писало в Geo): cleaner на adfe103 удаляет
`InventorySample_*.csv` из Geo каждые 15s. После деплоя ssv684 —  
`touch /tmp/inventory_sample_cleanup_stop` и дальше только `inventory_sample_ctl.sh`.

## Пути доставки

| Этап | Путь |
|---|---|
| FE out | `FCGIRtbServer/Out/InventorySample.ram/InventorySample_*.csv` |
| SyncLogs | `adbe00:/opt/foros/server/var/log/Predictor/ResearchLogs/InventorySample` |
| CH stage | `default.inventory_events_sample` |
| Rollup | `bin/inventory_events_to_planning.sh` → `inventory_planning_daily` |

## Rollup в отчёт (adbe00 → UI)

Сырой stage уже пишется uploader’ом. Чтобы bid requests появились в UI
(`v_inventory_planning_daily`), нужен почасовой rollup:

```bash
# на adbe00
/opt/foros/server/bin/inventory_events_to_planning.sh status
/opt/foros/server/bin/inventory_events_to_planning.sh once
/opt/foros/server/bin/inventory_events_to_planning.sh backfill 2026-11-29 2026-11-30
```

Cron (`/etc/cron.d/inventory-planning-rollup`):

- каждый час в :20 — `once` (час `now-2h`, лаг под SyncLogs/uploader)
- 01:30 — `catchup-yesterday`

Идемпотентность: таблица `inventory_planning_rollup_watermark`. Один час
не льётся дважды (иначе AggregatingMergeTree удвоит метрики).

Дни, залитые вручную до watermark, помечать:
`inventory_events_to_planning.sh seed-day YYYY-MM-DD`.

### Wins / показы

Семпл пишет `bid_requests` с `imps=0`. Отдельный job заливает показы из
`RImpression_recent` (100%, без экстраполяции):

```bash
/opt/foros/server/bin/inventory_wins_to_planning.sh once
/opt/foros/server/bin/inventory_wins_to_planning.sh backfill 2026-11-25 2026-12-03
```

Cron (`/etc/cron.d/inventory-wins-rollup`): ежедневно 02:15 — `once` (вчера).

`bid_requests` в UI уже экстраполированы (`× 1/sample_rate`, при 2% ≈ ×50).
Показы — нет.

### Новые срезы (make/model/carrier/…)

DDL: `docs/sql/inventory_events_expand_dims.sql`.  
FE пишет расширенный CSV после релиза бинаря; до релиза колонки пустые.

Canary SyncLogs route сейчас ограничен **adfe103** (hot-patch на adbe00).
В CMS (`SyncLogs.xsl`) маршрут на все FE — попадёт в config RPM при следующем cfgen.

## Быстрый чеклист «хвост не копится»

```bash
# FE
inventory_sample_ctl.sh status
inventory_sample_ctl.sh space

# BE
ls /opt/foros/server/var/log/Predictor/ResearchLogs/InventorySample | tail
clickhouse-client -h click00 -q \
  "SELECT count(), max(event_time) FROM default.inventory_events_sample"
```
