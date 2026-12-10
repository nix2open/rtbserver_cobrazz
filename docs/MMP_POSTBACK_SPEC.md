# ТЗ: приём и отображение MMP postback (S2S)

**Статус:** спецификация для реализации  
**Дата:** 2026-03-10 (дополнено: AppMetrica S2S + postback по официальной доке)  
**Контекст:** DSP Genius Desk (`rtbserver_cobrazz` / ветка `modern`)  
**Связанное:** `/conv` ActionFrontend (CPA pixel), `docs/RTB_RELEASE.md`, `ActionRequests` / `ActionStats`  
**Внешний референс контракта:** `ssp.al-adtech.com/api/verificator/mmp` (AppsFlyer / Adjust / AppMetrica / MyTracker)  
**AppMetrica docs:** [S2S](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/s2s), [трекинг-ссылка](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/tracking-specification), [postback macros](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/postback-specification)

Эта спецификация фиксирует решение. Не натягивать MMP на `/conv`. Не выбирать архитектуру заново без явного запроса.

---

## 1. Цель

Принимать **S2S postback** от MMP (install + post-install events), нормализовать в единую модель платформы через **per-MMP mapping config**, атрибутировать к нашему клику/показу по `click_id`, писать в **новые reporting-таблицы**, показывать в UI.

| Хотим | Не хотим в v1 |
|---|---|
| Один endpoint для всех MMP | Отдельный HTTP path на каждый MMP |
| Конфиг маппинга параметров per MMP | Хардкод имён query-параметров в C++ |
| Join по `click_id`, который мы отдали на клике | Только IFA-угадайка как основной путь |
| Сырой event log + hourly/daily rollups | Ломать схему `ActionRequests` / `ActionStats` |
| Опциональный bridge в CPA Action | Обязательный биллинг всех MMP events |
| Copy-paste URL из существующих шаблонов AF/Adjust/AM/MT | Переписывать макросы MMP под наши имена |

---

## 2. As-is

| Компонент | Статус |
|---|---|
| CPA pixel `/conv?convid=` | Есть; cookie/UID/IFA attribution |
| `fid=ifa/...` на ActionFrontend | Есть |
| `##IDFA##` / `##ADVERTISING_ID##` / `##REQUESTID##` | Есть в креативах |
| Endpoint `/api/verificator/mmp` | **Нет** |
| Per-MMP param mapping config | **Нет** |
| Склад `click_id → request/ccg/...` | **Нет** |
| `event_name` / `mmp_id` / organic/reject filters | **Нет** |
| CH/PG таблицы MMP reporting | **Нет** |
| UI installs / in-app events | **Нет** |

`/conv` **не** является целевым путём для MMP. Он остаётся для web CPA. MMP — отдельный продукт с отдельным ingest и reporting.

---

## 3. Решение (архитектура)

```text
Creative click URL
  → в MMP tracker подставляем наш click_id + device ids
  → пишем MmpClick (click_id → request_id, cc_id, ccg_id, ...)

MMP (AF / Adjust / AppMetrica / MyTracker)
  → S2S GET/POST https://<edge>/api/verificator/mmp?mmp_id=N&cloud_id=...&...
  → MmpIngest (новый сервис или модуль FE)
       1) auth / cloud_id
       2) load MmpConnector config by mmp_id
       3) map query/body → CanonicalMmpEvent
       4) filters (organic, rejected, missing click_id, ...)
       5) lookup MmpClick by click_id
       6) dedup
       7) write MmpEvent raw + rollup counters
       8) optional: bridge → action_taken (CPA)
  → HTTP 204/200 (+ 1x1 optional)
```

**Где ставить ingest**

| Вариант | Вердикт |
|---|---|
| Расширить `ActionFrontend` / `/conv` | **Нет** — другой контракт, другая атрибуция, другой dedup |
| Новый модуль на FE рядом с ActionServer (`MmpFrontend` / path на том же nginx) | **Да для v1** — low latency edge, тот же colo, что клики |
| Отдельный Python/FastAPI на `sv01` / `adbe` | Только как временный shadow/proxy; канон — edge FE |

Nginx: новый `location` `/api/verificator/mmp` → `tr*-FCGIActionServer` **или** отдельный `tr*-FCGIMmpServer`. Предпочтительно **отдельный process name**, чтобы рестарт MMP не ронял CPA `/conv` (`docs/RTB_RELEASE.md`).

---

## 4. Каноническая модель события

Все MMP сводятся к одному внутреннему объекту `CanonicalMmpEvent`.  
Имена **внутренних** полей стабильны. Имена query-параметров MMP живут только в конфиге маппинга.

### 4.1 Обязательные / ключевые поля

| Internal field | Тип | Смысл |
|---|---|---|
| `mmp_id` | UInt16 | 1=AppsFlyer, 2=Adjust, 3=AppMetrica, 4=MyTracker, … |
| `cloud_id` | String | Tenant / advertiser integration key |
| `click_id` | String | Наш click id, отданный MMP на клике |
| `event_name` | String | `install` или имя in-app event (нормализованное) |
| `event_time` | DateTime64(3,'UTC') | Время события у MMP |
| `install_time` | DateTime64(3,'UTC') Nullable | Время install |
| `idfa` | String | iOS IDFA (lower) |
| `gaid` | String | Android GAID / advertising id (lower) |
| `app_id` | String | Bundle / package / AF app id |
| `ip` | String | IP из MMP |
| `revenue` | Decimal(18,6) | Revenue события |
| `currency` | FixedString/LC String | ISO currency |

### 4.2 Атрибуция и качество

| Internal field | Тип | Смысл |
|---|---|---|
| `is_impression_based` | UInt8 | 1 = view-through / post-view |
| `is_attributed` | Int8 | 1/0/−1(unknown) |
| `is_organic` | UInt8 | 1 = organic |
| `is_retargeting` | UInt8 | retargeting / reattribution |
| `is_rejected` | UInt8 | fraud / blocked |
| `blocked_reason` | String | reason code/text |
| `blocked_sub_reason` | String | |
| `blocked_reason_value` | String | |

### 4.3 Контекст приложения / кампании MMP

| Internal field | Тип | Смысл |
|---|---|---|
| `app_name` | String | |
| `os` | LowCardinality(String) | ios/android/… |
| `lang` | LowCardinality(String) | |
| `wifi` | LowCardinality(String) | connection type |
| `campaign_name` | String | имя кампании **у MMP** |
| `campaign_id_ext` | String | id кампании у MMP |
| `site_id_ext` | String | publisher/site id у MMP |
| `advertising_id` | String | доп. device advertising id, если отдельно от idfa/gaid |
| `event_value` | String | raw JSON / custom params (до 4 KiB) |
| `transaction_id` | String | уникальный id наступления события у MMP (AM `{transaction_id}`) — лучший dedup key |
| `match_type` | LowCardinality(String) | как сматчили install: `referrer` / `fingerprint` / `identifier` |
| `oaid` | String | Huawei OAID |
| `raw_query` | String | опционально полный query для debug (TTL короткий) |

### 4.4 Поля join’а с нашей платформой (заполняет ingest после lookup)

| Internal field | Тип | Смысл |
|---|---|---|
| `join_status` | Enum/LC | `matched` / `unmatched` / `expired` / `duplicate` / `filtered` |
| `request_id` | String | наш request id |
| `cc_id` | UInt32 | |
| `ccg_id` | UInt32 | |
| `campaign_id` | UInt32 | |
| `adv_account_id` | UInt32 | |
| `tag_id` | UInt32 | |
| `colo_id` | UInt32 | |
| `uid` | String | наш user id, если был на клике |
| `click_time` | DateTime('UTC') Nullable | |
| `action_id` | UInt32 Nullable | если bridge в CPA Action |

### 4.5 Нормализация `event_name`

| Правило | Результат |
|---|---|
| пусто + есть `install_time` и это install-postback MMP | `install` |
| AppsFlyer install postback | `install` |
| Adjust activity kind install / пустой event | `install` |
| иначе | lower-case trim исходного `event_name` |
| alias map в конфиге (`af_purchase` → `purchase`) | после lower-case |

---

## 5. S2S endpoint

### 5.1 URL

```text
GET|POST https://<adserving-domain>/api/verificator/mmp
```

- Query string — основной контракт (как у al-adtech).
- POST: `application/x-www-form-urlencoded` или JSON body; при конфликте **query побеждает** (проще для MMP templates).
- Ответ успех: **HTTP 200 OK** (канон). AppMetrica считает успешным **только 200**; иначе ретраит 24ч каждые 5–10 мин. Не отвечать 204 на проде для AM.
- Допустимо тело пустое или 1×1 gif; статус важнее тела.
- Ответ клиентская ошибка маппинга/валидации: **400** + короткий plaintext (для AM лучше тоже **200** + `join_status=filtered` в логе, чтобы не крутить ретраи на «битом» событии — решение per connector: `success_http_status` / `always_200_on_accept`).
- Auth fail: **403** (cloud disabled / bad token).
- Internal: **500** (MMP может ретраить — ingest идемпотентен по dedup key).

### 5.2 Обязательные query-параметры на входе (до маппинга)

Эти имена **фиксированы** на нашем edge (как в готовых URL):

| Param | Обязателен | Смысл |
|---|---|---|
| `mmp_id` | да | Выбор connector config |
| `cloud_id` | да | Tenant / integration |

Все остальные имена приходят из макросов MMP и читаются **только через mapping config**.

### 5.3 Auth

v1: `cloud_id` должен существовать в конфиге и быть `enabled`.  
Опционально: shared secret в header `X-Mmp-Token` или query `token=` (per cloud).  
Не логировать token в raw_query.

### 5.4 Идемпотентность / dedup

Dedup key (в порядке предпочтения):

1. если есть `transaction_id` (AppMetrica `{transaction_id}`): `(cloud_id, mmp_id, transaction_id)`  
2. `(cloud_id, mmp_id, click_id, event_name, event_time, idfa|gaid)`  
3. если `click_id` пуст: `(cloud_id, mmp_id, event_name, event_time, idfa|gaid, app_id)`

Окно dedup: **7 суток** (конфиг). Повтор → `join_status=duplicate`, HTTP всё равно **200** (чтобы MMP не ретраил вечно), в raw log — `is_duplicate=1`.

---

## 6. Per-MMP mapping config

### 6.1 Идея

Под каждый `mmp_id` — JSON-конфиг, который говорит:

> «параметр X из S2S → наше поле Y; тип; default; transform»

Ingest **не знает** про `(event_time)` AppsFlyer vs `{created_at}` Adjust. Он знает только mapping.

### 6.2 Расположение конфигов

| Файл / store | Назначение |
|---|---|
| `/opt/foros/server/etc/mmp/connectors.json` | Каталог MMP connectors (маппинги) |
| `/opt/foros/server/etc/mmp/clouds.json` | Tenant `cloud_id` → adv_account, filters, event aliases, Action bridge |
| Hot-reload по mtime | Как `src_qps.json` / BidPrice |

Альтернатива позже: PG tables `mmp_connector`, `mmp_cloud` + UI. v1 — файлы на FE + раскат конфигов.

### 6.3 Схема `connectors.json`

```json
{
  "version": 1,
  "connectors": [
    {
      "mmp_id": 1,
      "name": "appsflyer",
      "enabled": true,
      "mapping": {
        "event_time":   { "from": "ts_event", "type": "unix_seconds" },
        "install_time": { "from": "ts_install", "type": "unix_seconds" },
        "event_name":   { "from": "event_name", "type": "string", "default": "install" },
        "event_value":  { "from": "event_value", "type": "string" },
        "ip":           { "from": "ip", "type": "string" },
        "app_id":       { "from": "app_id", "type": "string" },
        "app_name":     { "from": "app_name", "type": "string" },
        "idfa":         { "from": "idfa", "type": "string", "transform": ["lower", "strip"] },
        "gaid":         { "from": ["gaid", "advertisers_id"], "type": "string", "transform": ["lower", "strip"] },
        "click_id":     { "from": "click_id", "type": "string" },
        "site_id_ext":  { "from": "site_id", "type": "string" },
        "is_impression_based": {
          "from": "is_imp",
          "type": "enum_bool",
          "true_values": ["1", "true", "impression", "view"]
        },
        "campaign_name": { "from": "campaign_name", "type": "string" },
        "campaign_id_ext": { "from": "campaign_id", "type": "string" },
        "advertising_id": { "from": "advertisers_id", "type": "string" },
        "is_organic": { "from": "is_organic", "type": "bool01" },
        "is_retargeting": { "from": "is_ret", "type": "bool01" },
        "lang": { "from": "lang", "type": "string" },
        "revenue": { "from": "revenue", "type": "decimal" },
        "currency": { "from": "currency", "type": "string", "transform": ["upper"] },
        "is_rejected": {
          "from": "is-rejected",
          "type": "bool01"
        },
        "blocked_reason": { "from": "blocked-reason", "type": "string" },
        "blocked_sub_reason": { "from": "blocked-sub-reason", "type": "string" },
        "blocked_reason_value": { "from": "blocked-reason-value", "type": "string" },
        "os": { "from": "os", "type": "string", "transform": ["lower"] },
        "wifi": { "from": "wifi", "type": "string" }
      }
    }
  ]
}
```

### 6.4 Правила маппинга

| Правило | Поведение |
|---|---|
| `from: "name"` | Взять query/body param `name` |
| `from: ["a","b"]` | Первый непустой |
| нет param | `default`, иначе null/empty |
| `type: unix_seconds` | int/float epoch → UTC DateTime |
| `type: unix_millis` | ms epoch |
| `type: iso8601` | parse ISO |
| `type: bool01` | `1/true/yes` → 1, иначе 0 |
| `type: enum_bool` | `true_values` → 1 |
| `type: decimal` | parse float; пусто → 0 |
| `type: const` | взять `value` из mapping (не из query); для default `is_attributed` и т.п. |
| `transform` | pipeline: `lower`, `upper`, `strip`, `replace_empty_with_null` |
| неизвестный internal field | ошибка при загрузке конфига (fail closed на reload) |

### 6.5 Готовые connectors (v1 must-have)

Ниже — канонические mapping’и под **уже используемые** URL.  
При раскате вставить в `connectors.json` один-в-один.

#### AppsFlyer — `mmp_id=1`

Шаблон postback (host заменить на наш):

```text
https://<edge>/api/verificator/mmp?ts_event=(event_time)&ts_install=(install_time)&event_name=(event_name)&event_value=(event_value)&ip=(ip)&app_id=(app_id)&app_name=(app_name)&idfa=(idfa)&gaid=(android_id)&mmp_id=1&click_id=(cid)&cloud_id={CLOUD_ID}&site_id=(publisher_id)&is_imp=(attributed_touch_type)&campaign_name=(c)&campaign_id=(af_c_id)&advertisers_id=(advertising_id)&is_organic=(is_organic)&is_ret=(is_retargeting)&lang=(language)&revenue=(event_revenue)&currency=(currency)&is-rejected=(is-rejected)&blocked-reason=(blocked_reason)&blocked-sub-reason=(blocked_sub_reason)&blocked-reason-value=(blocked_reason_value)&os=(platform)&wifi=(wifi)
```

| S2S param | Internal |
|---|---|
| `ts_event` | `event_time` (unix_seconds) |
| `ts_install` | `install_time` |
| `event_name` | `event_name` |
| `event_value` | `event_value` |
| `ip` | `ip` |
| `app_id` | `app_id` |
| `app_name` | `app_name` |
| `idfa` | `idfa` |
| `gaid` | `gaid` |
| `click_id` | `click_id` |
| `site_id` | `site_id_ext` |
| `is_imp` | `is_impression_based` |
| `campaign_name` | `campaign_name` |
| `campaign_id` | `campaign_id_ext` |
| `advertisers_id` | `advertising_id` (+ fallback в `gaid` если gaid пуст) |
| `is_organic` | `is_organic` |
| `is_ret` | `is_retargeting` |
| `lang` | `lang` |
| `revenue` | `revenue` |
| `currency` | `currency` |
| `is-rejected` | `is_rejected` |
| `blocked-reason` | `blocked_reason` |
| `blocked-sub-reason` | `blocked_sub_reason` |
| `blocked-reason-value` | `blocked_reason_value` |
| `os` | `os` |
| `wifi` | `wifi` |

#### Adjust — `mmp_id=2`

```text
https://<edge>/api/verificator/mmp?ts_event={created_at}&ts_install={installed_at}&event_name={event_name}&ip={ip_address}&app_id={app_id}&app_name={app_name}&idfa={idfa}&gaid={gps_adid}&mmp_id=2&click_id={astalab_click_id}&cloud_id={CLOUD_ID}&is_imp={impression_based}&is_attributed=attributed_touch_type&campaign_name={campaign_name}&is_reattr={is_reattributed}&lang={language}&revenue={revenue_float}&currency={currency}&blocked-reason={rejection_reason}&os={os_name}
```

| S2S param | Internal |
|---|---|
| `ts_event` | `event_time` |
| `ts_install` | `install_time` |
| `event_name` | `event_name` (пусто → `install` для install callback) |
| `ip` | `ip` |
| `app_id` / `app_name` | same |
| `idfa` / `gaid` | same |
| `click_id` | `click_id` ← Adjust partner param `astalab_click_id` / `{label}` |
| `is_imp` | `is_impression_based` |
| `is_attributed` | `is_attributed` (literal/`enum`) |
| `campaign_name` | `campaign_name` |
| `is_reattr` | `is_retargeting` |
| `lang` / `revenue` / `currency` / `os` | same |
| `blocked-reason` | `blocked_reason`; непустой → `is_rejected=1` |

#### AppMetrica — `mmp_id=3`

Краткая каноническая postback URL (полный разбор outbound S2S + macros + mapping — **§19**):

```text
https://<edge>/api/verificator/mmp?mmp_id=3&cloud_id={CLOUD_ID}&click_id={click_id}&ts_event={conversion_timestamp}&ts_install={install_timestamp}&event_name={conversion_event_name}&event_value={conversion_event_json}&transaction_id={transaction_id}&ip={click_ipv6}&app_id={app_package_name}&idfa={ios_ifa}&gaid={google_aid}&oaid={oaid}&is_imp={attributed_touch_type}&match_type={match_type}&os={os_name}&lang={device_locale}&revenue={price}&currency={currency}
```

`is_attributed` = const `1` в connector (атрибуцированный postback). Успех для AM = **HTTP 200**.

#### MyTracker attributed — `mmp_id=4`

```text
https://<edge>/api/verificator/mmp?ts_event={mt_event_ts}&ts_install={mt_install_ts}&event_name={mt_event_name}&event_value={mt_event_custom_params_json}&ip={mt_attribution_ip}&app_id={mt_bundle_id}&idfa={mt_idfa}&gaid={mt_gaid}&mmp_id=4&click_id={mt_click_id}&cloud_id={CLOUD_ID}&is_imp={mt_attribution_by_post_view}&is_attributed=1&revenue={mt_payment_sum_rub}&currency={mt_currency_code}&os={os_name}&wifi={mt_event_connection_type}
```

#### MyTracker unattributed — тот же `mmp_id=4`, `is_attributed=0`

Тот же connector. Разница только в значении `is_attributed`. Фильтр «принимать ли unattributed» — в `clouds.json`, не в connector.

### 6.6 `clouds.json`

```json
{
  "version": 1,
  "clouds": {
    "acme_ios_prod": {
      "enabled": true,
      "adv_account_id": 12345,
      "token": "",
      "accept_organic": false,
      "accept_rejected": false,
      "accept_unattributed": false,
      "accept_retargeting": true,
      "click_ttl_days": 7,
      "event_aliases": {
        "af_purchase": "purchase",
        "purchase_success": "purchase"
      },
      "install_event_names": ["install", "af_install"],
      "action_bridge": {
        "enabled": false,
        "events": {
          "install": { "action_id": 1001 },
          "purchase": { "action_id": 1002, "pass_revenue": true }
        }
      }
    }
  }
}
```

---

## 7. Click id: выдача и join

Без этого postback бесполезен для атрибуции к нашим кампаниям.

### 7.1 Формат `click_id`

```text
<base64url(request_id)>.<base64url(cc_id)>.<hmac8>
```

или opaque UUID, если есть отдельный store.  
Требования: URL-safe, ≤ 128 chars, уникален на клик/показ tracking touch.

**Рекомендация v1:** opaque `UUID` / `request_id` string, который мы уже умеем логировать; HMAC опционален во v1.2.

Минимум: **`click_id = ##REQUESTID##`** (или новый макрос `##MMPCLICKID##` = request_id), если гарантируем запись клика с этим id.

### 7.2 Когда писать `MmpClick`

На **click** (предпочтительно) или на **impression+click track**, когда креатив уходит в app campaign:

| Поле | Источник |
|---|---|
| `click_id` | макрос / generated |
| `request_id` | request |
| `cc_id`, `ccg_id`, `campaign_id`, `adv_account_id` | selected creative |
| `tag_id`, `colo_id`, `source_id` | request |
| `uid`, `idfa`, `gaid` | user / device |
| `click_time` | now |
| `cloud_id` | из creative / CCG / account MMP settings |
| `app_id` | optional from creative ext |

Хранение: ClickHouse `default.mmp_clicks` (hot path async log) **и/или** Redis/Rocks с TTL = `click_ttl_days` для быстрого lookup на ingest.

**Lookup path v1:** local/near cache (Redis на colo или UserBind-like) keyed by `click_id`. CH — source of truth для reporting, не для sync join на hot postback (если только CH — допустим async enrich, но UI «matched» будет лагать).

Спека требует:

1. Sync lookup store TTL 7–30 days.  
2. Async mirror в CH `mmp_clicks` для аудита.

### 7.3 Макросы в креативе / tracking URL

| Макрос | Назначение |
|---|---|
| `##MMPCLICKID##` | наш click_id в MMP URL |
| `##IDFA##` / `##ADVERTISING_ID##` | device |
| `##REQUESTID##` | fallback / debug |

Примеры click URL:

**AppsFlyer**

```text
https://app.appsflyer.com/<APP_ID>?pid=<PARTNER>&clickid=##MMPCLICKID##&idfa=##IDFA##&advertising_id=##ADVERTISING_ID##
```

**Adjust**

```text
https://app.adjust.com/<TRACKER>?label=##MMPCLICKID##&idfa=##IDFA##&gps_adid=##ADVERTISING_ID##
```

(в Adjust callback `{label}` / partner `astalab_click_id` должен вернуть тот же id)

### 7.4 Join на postback

```text
if click_id empty → join_status=unmatched (или filtered, если cloud запрещает)
else lookup(click_id):
  miss → unmatched
  hit but click_time older than click_ttl_days → expired
  hit → matched, copy dims
```

IFA secondary match (**только fallback**, не primary): если `click_id` пуст и cloud `allow_ifa_fallback=true`, искать последний клик по `idfa|gaid` + `adv_account_id` в TTL. По умолчанию **выключено**.

---

## 8. Фильтры приёма

Порядок:

1. `mmp_id` unknown / disabled → 400  
2. `cloud_id` unknown / disabled / bad token → 403  
3. Map → CanonicalMmpEvent  
4. `is_rejected` и `!accept_rejected` → `join_status=filtered`, 204  
5. `is_organic` и `!accept_organic` → filtered, 204  
6. `is_attributed=0` и `!accept_unattributed` → filtered, 204  
7. `is_retargeting` и `!accept_retargeting` → filtered, 204  
8. Dedup → duplicate, 204  
9. Click join  
10. Persist + optional Action bridge  

Filtered/duplicate **всегда** пишем в raw (с статусом), чтобы UI показывал «пришло, но отброшено».

---

## 9. Связь с CPA `/conv` (Action bridge)

Опционально, per cloud + event:

```text
matched + action_bridge.enabled + event in map
  → CampaignManager.action_taken(action_id, value?, order_id=dedup_key, fid=ifa/...)
```

Правила:

- Bridge **не** заменяет MMP reporting.  
- `order_id` = стабильный dedup key, чтобы Action dedup (~60s) + наш MMP dedup не плодили дубли в биллинге.  
- Не бридждить organic/rejected.  
- Не бридждить `unmatched`, если cloud не разрешил явно.

---

## 10. Reporting: новые таблицы

DDL: `docs/sql/mmp_postback_ddl.sql`.

### 10.1 Слои

| Слой | Таблица | Назначение |
|---|---|---|
| Clicks | `default.mmp_clicks` | что отдали в MMP |
| Raw events | `default.mmp_events` | каждый S2S hit (канон + join) |
| Hourly rollup | `stat.mmp_stats_hourly` | UI / API aggregations |
| Daily rollup | `stat.mmp_stats_daily` | дневные отчёты |
| Dicts | `dict.mmp_connectors` / optional | имена MMP |

PG mirror для `stat.*` — по тому же принципу, что LogGeneralizer dual-write, **если** UI читает PG. Канон аналитики — ClickHouse `click00`.

### 10.2 `default.mmp_clicks`

Grain: 1 row per issued click_id.  
Engine: MergeTree, TTL 60 дней (или дольше для attribution audit).

Ключевые поля: `click_time`, `click_id`, `request_id`, `cc_id`, `ccg_id`, `campaign_id`, `adv_account_id`, `tag_id`, `colo_id`, `source_id`, `uid`, `idfa`, `gaid`, `cloud_id`, `app_id`.

### 10.3 `default.mmp_events`

Grain: 1 row per accepted HTTP hit (включая filtered/duplicate/unmatched).  
Engine: MergeTree, partition by day, TTL 180 дней raw / настраиваемо.

Все поля CanonicalMmpEvent + `ingest_time`, `join_status`, `is_duplicate`, `http_status`, `connector_version`.

Индексы/ORDER BY: `(event_date, cloud_id, mmp_id, event_name, click_id)`.

### 10.4 `stat.mmp_stats_hourly`

SummingMergeTree (или Aggregating) grain:

```text
event_hour,
cloud_id, mmp_id, adv_account_id,
campaign_id, ccg_id, cc_id, tag_id, colo_id,
app_id, event_name, os,
join_status, is_organic, is_rejected, is_impression_based, is_retargeting, is_attributed
```

Metrics:

| Metric | Смысл |
|---|---|
| `events` | число hits |
| `installs` | events where event_name in install set |
| `matched_events` | join_status=matched |
| `unmatched_events` | |
| `filtered_events` | |
| `duplicate_events` | |
| `revenue` | sum revenue (в исходной currency — см. ниже) |
| `revenue_usd` | optional FX later; v1 можно 0 |
| `unique_click_ids` | approx uniq |
| `unique_devices` | approx uniq idfa/gaid |

Currency: v1 хранить `revenue` только если одна currency на cloud **или** отдельный rollup key `currency`.  
Решение v1: **добавить `currency` в grain**, `revenue` суммировать только внутри currency.

### 10.5 `stat.mmp_stats_daily`

То же grain без hour (`event_date` вместо `event_hour`).  
Построение: MaterializedView from `mmp_events` **или** отдельный aggregator job (как LG). Предпочтительно **MV из raw** для простоты ops.

### 10.6 Что не делать

- Не писать MMP installs в `ActionRequests` как единственный путь.  
- Не расширять `RAction` ad-hoc строками URL.  
- Не класть raw query без TTL/PII policy (idfa — PII; доступ ограничить).

---

## 11. Отображение (UI / API)

### 11.1 Минимальный продукт UI

Отдельный раздел или сервис `services/mmp-report-ui` (как inventory-planning / bid-price):

| Экран | Данные |
|---|---|
| Overview | installs, events, matched rate, revenue by day |
| By app | app_id / app_name |
| By campaign | наши `campaign_id`/`ccg_id` (matched) + MMP `campaign_name` |
| By event | event_name funnel |
| Diagnostics | unmatched / filtered / duplicate / rejected reasons |
| Event log | tail из `mmp_events` с фильтрами |

### 11.2 API (read)

```text
GET /api/mmp/stats?from=&to=&grain=hour|day&group_by=event_name,app_id&cloud_id=
GET /api/mmp/events?from=&to=&click_id=&event_name=&join_status=&limit=
GET /api/mmp/clouds
GET /api/mmp/connectors
```

Backend читает CH. Auth как у других internal UI на `sv01`/`adbe`.

### 11.3 Метрики здоровья ingest (Prometheus)

| Metric | Смысл |
|---|---|
| `mmp_ingest_total{mmp_id,cloud,result}` | result=ok\|filtered\|duplicate\|unmatched\|error |
| `mmp_ingest_join_matched_total{mmp_id}` | |
| `mmp_ingest_latency_ms` | |

---

## 12. Поток данных end-to-end

```text
1. Оператор создаёт cloud_id, кладёт в clouds.json, выдаёт postback URL клиенту/MMP.
2. В креативе app-кампании click URL MMP с ##MMPCLICKID##.
3. FE на клике пишет mmp_clicks (+ sync store).
4. MMP шлёт S2S на /api/verificator/mmp?...
5. Ingest маппит, фильтрует, join, пишет mmp_events; MV обновляет rollups.
6. UI показывает installs/events; diagnostics по unmatched.
7. (opt) bridge → Action для CPA billing.
```

---

## 13. Фазы внедрения

### Фаза 0 — контракт и DDL

- [ ] Этот документ + `docs/sql/mmp_postback_ddl.sql` на `click00`
- [ ] `connectors.json.example` / `clouds.json.example` в `bin/` или `CMS/`
- [ ] Согласовать edge hostname (`ad.new-programmatic.com` / новый)

### Фаза 1 — ingest без join (shadow)

- [ ] `MmpFrontend` + nginx location
- [ ] Mapping engine + 4 connectors
- [ ] Пишем `mmp_events` с `join_status=unmatched` всегда
- [ ] Метрики + смоук curl по 4 шаблонам

### Фаза 2 — click_id + join

- [ ] Макрос `##MMPCLICKID##`
- [ ] Запись `mmp_clicks` + sync lookup store
- [ ] Join на ingest; matched rate в метриках

### Фаза 3 — rollups + UI

- [ ] MV / `mmp_stats_hourly|daily`
- [ ] Read API + простой UI (overview + diagnostics)

### Фаза 4 — filters polish + Action bridge

- [ ] cloud filters + event aliases
- [ ] optional CPA bridge
- [ ] docs для операторов (copy-paste URLs)

Релиз FE — только по `docs/RTB_RELEASE.md`, canary `adfe103`. Рестарт только MMP/Action-связанных процессов, не всей фермы.

---

## 14. Тест-план (обязательный)

1. **Mapping unit:** для каждого connector — fixture query → CanonicalMmpEvent golden JSON.  
2. **Curl smoke:** 4 URL с тестовыми макросами, ожидать 204 и row в `mmp_events`.  
3. **Filter:** organic=1 при `accept_organic=false` → filtered.  
4. **Dedup:** два одинаковых hit → второй duplicate.  
5. **Join:** заранее insert `mmp_clicks`, postback с тем `click_id` → matched + dims.  
6. **Expire:** click старше TTL → expired.  
7. **Bridge off/on:** purchase event → есть/нет ActionRequest.  
8. **UI:** hourly installs совпадают с `countIf` из raw за тот же час.

---

## 15. Нефункциональные требования

| Тема | Требование |
|---|---|
| Latency ingest | p99 < 50ms без bridge; с bridge — best-effort async предпочтительнее sync CM call |
| Availability | MMP postback loss недопустим на уровне «молча 5xx»; лучше **200** + `join_status=filtered` в логе |
| PII | idfa/gaid/ip — ограничить доступ; не светить в публичных логах FE error |
| Config reload | без рестарта процесса; bad JSON → keep last good + alert |
| Совместимость | `/conv` поведение не менять |
| Масштаб | ориентир: << bid RPS; тысячи postback/мин фермы достаточно для v1 single-thread pool |

---

## 16. Решения, которые зафиксированы

1. Один path `/api/verificator/mmp`, различие MMP только `mmp_id` + mapping config.  
2. Внутренняя каноническая модель стабильна; внешние имена — только в JSON mapping.  
3. Primary attribution = `click_id` join; IFA — fallback opt-in.  
4. Новые CH таблицы; не ломать ActionStats.  
5. Готовые URL AppsFlyer/Adjust/AppMetrica/MyTracker поддерживаются без переименования их query keys.  
6. `cloud_id` — обязательный tenant key.  
7. Raw пишем всегда (включая filtered), rollups — для UI.  
8. AppMetrica: outbound S2S click/impression по их [S2S](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/s2s); inbound postback success = **HTTP 200**; конфиг `mmp_id=3` зафиксирован в §19 и `bin/mmp/connectors.json.example`.

---

## 17. Open questions (не блокируют фазу 0–1)

| # | Вопрос | Default если нет ответа |
|---|---|---|
| 1 | Точный public hostname edge | тот же adserving domain, что `/conv` |
| 2 | Sync store для click lookup (Redis vs local) | Redis/colo cache; fallback async unmatched→enrich job |
| 3 | Нужен ли PG mirror rollups | только CH, пока UI на CH |
| 4 | FX в `revenue_usd` | не в v1 |
| 5 | Отдельный RPM process vs модуль ActionServer | отдельный `FCGIMmpServer` |
| 6 | UI: новый сервис vs вкладка Genius Web | новый `services/mmp-report-ui` на sv01 |

---

## 18. Файлы, которые появятся при реализации

| Путь | Назначение |
|---|---|
| `docs/MMP_POSTBACK_SPEC.md` | эта спека |
| `docs/sql/mmp_postback_ddl.sql` | CH DDL |
| `bin/mmp/connectors.json.example` | 4 MMP mappings |
| `bin/mmp/clouds.json.example` | sample cloud |
| `Frontends/Modules/MmpFrontend/` | ingest |
| `CMS/Plugin/xslt/Frontend/nginx/...` | location |
| `services/mmp-report-ui/` | reporting UI (фаза 3) |

Не начинать реализацию FE до утверждения фазы 0 DDL и примеров mapping на реальных postback-строках от MMP.

---

## 19. AppMetrica (`mmp_id=3`) — полная интеграция

Источники (официальная документация Яндекса):

- [S2S интеграция](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/s2s) — мы **отправляем** клик/показ в AppMetrica  
- [Параметры трекинг-ссылки](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/tracking-specification)  
- [Параметры postback](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/postback-specification) — AppMetrica **шлёт** нам install/event  

Два независимых направления:

```text
[A] Наш FE/трекер  --S2S GET-->  AppMetrica redirect|impression.appmetrica.yandex.com
[B] AppMetrica     --postback-->  наш /api/verificator/mmp?mmp_id=3&...
```

### 19.1 Outbound: S2S клик/показ в AppMetrica

Пользователь уходит в стор **напрямую**; сеть обязана сама дернуть tracking/impression URL «как браузер», с сервера.

| | Click | Impression |
|---|---|---|
| Host | `https://redirect.appmetrica.yandex.com/serve/<TRACKING_ID>` | `https://impression.appmetrica.yandex.com/serve/<TRACKING_ID>` |
| Ответ AM | **204 No Content** | **204 No Content** |
| Окно | клик/показ должен доехать в AM **не позже 12 часов** после события | то же |

#### Обязательные query (S2S)

| Param AM | Обязателен | Наш источник | Примечание |
|---|---|---|---|
| `device_ip` | да | IP устройства из bid/click | URL-encoded; IPv4/IPv6 |
| `device_ua` | да | User-Agent устройства | URL-encoded |
| `click_timestamp` | да | UTC unix seconds клика/показа | |

#### Рекомендуемые / для атрибуции

| Param AM | Наш источник | Примечание |
|---|---|---|
| `click_id` | `##MMPCLICKID##` | **обязателен для нашего join** на postback `{click_id}` |
| `external_click_id` | тот же или доп. id | для InstallReferrer, если `click_id` нельзя |
| `noredirect` | `1` | default 1; учесть клик без редиректа на стор |
| `google_aid` | `##ADVERTISING_ID##` | как с устройства |
| `idfa` | `##IDFA##` | в S2S доке param = `idfa`; в обычной трекинг-ссылке часто `ios_ifa` |
| `oaid` | Huawei OAID если есть | |

Для Android InstallReferrer: в store URL  
`referrer=appmetrica_click_id%3D<CLICK_ID>` **и** тот же id в GET на AM.

#### Шаблон outbound click (канон для креатива / click-сервиса)

```text
https://redirect.appmetrica.yandex.com/serve/<TRACKING_ID>?noredirect=1&click_id=##MMPCLICKID##&device_ip=##DEVICE_IP##&device_ua=##DEVICE_UA##&click_timestamp=##CLICK_TS##&google_aid=##ADVERTISING_ID##&idfa=##IDFA##&oaid=##OAID##
```

Impression — тот же query на `impression.appmetrica.yandex.com`.

Макросы `##DEVICE_IP##` / `##DEVICE_UA##` / `##CLICK_TS##` / `##OAID##` — добавить при реализации click path (если ещё нет). Без них S2S в AM **невалиден**.

`TRACKING_ID` и привязка к `cloud_id` / кампании — в `clouds.json` или creative ext:

```json
"appmetrica": {
  "tracking_id": "1019409635088005254",
  "send_impressions": false
}
```

### 19.2 Inbound: postback от AppMetrica к нам

Правила AM ([postback-specification](https://appmetrica.yandex.ru/docs/ru/mobile-tracking/postback-specification)):

| Правило | Значение для нас |
|---|---|
| Успех | только **HTTP 200 OK** |
| Иначе | ретрай 24ч, каждые 5–10 мин |
| Задержка | ~5 минут |
| Типы | install / in-app event / ecommerce / purchase / adrevenue |
| `{click_id}` | только на **атрибуцированных** postback; на unattributed пуст |

Наш ingest для `mmp_id=3`: всегда отвечать **200** на принятый HTTP (включая filtered/duplicate/unmatched после парсинга).  
`403`/`500` — только реально «попробуй позже» / auth; иначе AM будет долбить сутки.

### 19.3 Канонический postback URL для трекера AM

В UI AppMetrica (postback template / tracker postback) вставляется:

```text
https://<edge>/api/verificator/mmp?mmp_id=3&cloud_id=CLOUD_ID_VALUE&click_id={click_id}&transaction_id={transaction_id}&ts_event={conversion_timestamp}&ts_install={install_timestamp}&event_name={conversion_event_name}&event_value={conversion_event_json}&ip={click_ipv6}&app_id={app_package_name}&app_name={app_package_name}&idfa={ios_ifa}&gaid={google_aid}&oaid={oaid}&is_imp={attributed_touch_type}&match_type={match_type}&os={os_name}&lang={device_locale}&revenue={price}&currency={currency}&click_ts={click_timestamp}
```

`CLOUD_ID_VALUE` — литерал нашего cloud (не макрос AM).

Опционально добавить при необходимости:

| Макрос AM | Query param у нас | Зачем |
|---|---|---|
| `{install_ipv6}` | `install_ip` | IP на install |
| `{app_version_name}` | `app_version` | версия приложения |
| `{device_manufacturer}` / `{device_model}` / `{device_type}` | `device_*` | device dims |
| `{os_version}` | `os_version` | |
| `{order_id}` / `{product_id}` | `order_id` / `product_id` | покупки |
| `{inapp_transaction_id}` | `inapp_transaction_id` | InApp |
| `{ecom_revenue}` / `{ecom_type}` | `ecom_*` | ecommerce |
| `{appmetrica_device_id}` | `am_device_id` | их device id |
| `{profile_id}` | `profile_id` | |

v1 mapping обязан покрывать **обязательный канонический URL** выше; расширенные — optional fields → `event_value` или отдельные internal при появлении в DDL.

### 19.4 Mapping connector `mmp_id=3`

Зафиксировано в `bin/mmp/connectors.json.example`. Таблица:

| Query (наш URL) | Макрос AM | Internal field | type |
|---|---|---|---|
| `ts_event` | `{conversion_timestamp}` | `event_time` | unix_seconds |
| `ts_install` | `{install_timestamp}` | `install_time` | unix_seconds |
| `event_name` | `{conversion_event_name}` | `event_name` | string; default `install` |
| `event_value` | `{conversion_event_json}` | `event_value` | string |
| `transaction_id` | `{transaction_id}` | `transaction_id` | string (dedup #1) |
| `ip` | `{click_ipv6}` | `ip` | string |
| `app_id` | `{app_package_name}` | `app_id` | string |
| `app_name` | `{app_package_name}` | `app_name` | string (v1 тот же package) |
| `idfa` | `{ios_ifa}` | `idfa` | lower/strip |
| `gaid` | `{google_aid}` | `gaid` | lower/strip |
| `oaid` | `{oaid}` | `oaid` | lower/strip |
| `click_id` | `{click_id}` | `click_id` | string |
| `is_imp` | `{attributed_touch_type}` | `is_impression_based` | enum_bool: `impression`→1, `click`→0 |
| `match_type` | `{match_type}` | `match_type` | string (`referrer`\|`fingerprint`\|`identifier`) |
| `os` | `{os_name}` | `os` | lower |
| `lang` | `{device_locale}` | `lang` | string |
| `revenue` | `{price}` | `revenue` | decimal |
| `currency` | `{currency}` | `currency` | upper |
| `click_ts` | `{click_timestamp}` | (optional audit; не путать с event_time) | unix_seconds → можно в raw only |
| — | — | `is_attributed` | **const 1** |

`is_imp` / `attributed_touch_type`: значения AM = `click` \| `impression`.  
`true_values` для impression-based: `["impression"]` (не `1`).

Install postback: `event_name` часто пустой или имя установки — `default: "install"` + `install_event_names` в cloud.

### 19.5 Совместимость с прежним al-adtech URL

Старый шаблон:

```text
...&ts_event={conversion_timestamp}&ts_install={install_timestamp}&event_name={conversion_event_name}&event_value={conversion_event_json}&ip={click_ipv6}&app_id={app_package_name}&idfa={ios_ifa}&gaid={google_aid}&mmp_id=3&click_id={click_id}&cloud_id={CLOUD_ID}&is_imp={attributed_touch_type}&revenue={price}&currency={currency}
```

Поддерживается **как есть** (те же query keys). Канон §19.3 = тот же набор + `transaction_id` / `oaid` / `match_type` / `os` / `lang` — рекомендуется добавить в шаблон AM без ломки старого.

### 19.6 Connector flags для AppMetrica

В `connectors.json` для `mmp_id=3`:

```json
{
  "mmp_id": 3,
  "name": "appmetrica",
  "enabled": true,
  "success_http_status": 200,
  "always_200_after_parse": true,
  "docs": [
    "https://appmetrica.yandex.ru/docs/ru/mobile-tracking/s2s",
    "https://appmetrica.yandex.ru/docs/ru/mobile-tracking/postback-specification"
  ],
  "outbound": {
    "click_base": "https://redirect.appmetrica.yandex.com/serve/{tracking_id}",
    "impression_base": "https://impression.appmetrica.yandex.com/serve/{tracking_id}",
    "required_params": ["device_ip", "device_ua", "click_timestamp", "click_id"],
    "noredirect_default": "1",
    "max_lag_hours": 12
  },
  "mapping": { "...": "см. bin/mmp/connectors.json.example" }
}
```

### 19.7 Чеклист оператора AppMetrica

1. Создать `cloud_id` в `clouds.json`, выдать postback URL §19.3.  
2. В AppMetrica: media source / tracker → postback template с этим URL; conversion = install + нужные events.  
3. В креативе: outbound S2S URL §19.1 с `click_id=##MMPCLICKID##` + device_ip/ua/ts.  
4. Убедиться, что FE пишет `mmp_clicks` до/в момент S2S.  
5. Тест: install → у нас row в `mmp_events` с `mmp_id=3`, `join_status=matched`, ответ AM получил 200.  
6. Негатив: без `click_id` → unmatched; повтор `{transaction_id}` → duplicate + 200.
