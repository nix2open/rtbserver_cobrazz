# Оптимальная ставка OpenRTB — инструкция для агента

**Дата:** 2026-11-27, дополнение в тот же день: `win_price` и процент по source  
**Стек:** FE `OpenRtbBidRequestState` → async-лог → ClickHouse `click00` → UI на `adbe05`  
**Трафик:** только OpenRTB (`/openrtb`). Google, Yandex, Adfox, DAO, AdJson не трогать.  
**Релиз FE:** только по `docs/RTB_RELEASE.md`. Canary: `adfe103`. Рестарт только `tr*-FCGIRtbServer`.

Эта инструкция фиксирует решение. Не выбирать архитектуру заново и не ставить отдельный синхронный post-bid сервис.

---

## 1. Что это

Сервис считает рекомендуемую ставку для уже выбранного креатива и, в зависимости от режима, подменяет `seatbid.bid.price` в OpenRTB-ответе.

| Режим | Поведение |
|---|---|
| `off` | Ставку не трогать. Модель не вызывать. |
| `shadow` | Посчитать и записать в лог. В ответ уходит исходная ставка. |
| `margin` | Если расчёт **ниже** исходной ставки — подменить. Если расчёт **выше или равен** — отправить как есть. |
| `optimal` | Подменить и вниз, и вверх, в пределах потолка из §5. |

`margin` — сохранение маржи. `optimal` — оптимальная закупка. Оба режима включаются только после `shadow`.

Экономия возникает на first-price: биржа списывает нашу ставку. На second-price занижение ставки денег не сохраняет, только проигрывает аукцион. OpenRTB по умолчанию `at=2` (second-price). Поле `at` сейчас в `RequestInfo` не сохраняется.

---

## 2. Решение по мощности и месту

**На текущих машинах сервис строится.** Отдельный кластер и GPU не нужны.

Почему хватает CPU на FE:

- Считать надо только когда креатив уже выбран, а не на всём ingress. Снимок 2026-11-24: ~5.5–6k OpenRTB RPS на хост, ~115k RPS на ферму, bid response ~0.055%, timeout ~93%. Это снимок, не контракт: фаза 0 обязана перемерить именно число OpenRTB-бидов.
- Показы за 2026-11-26 (`default.RImpression_recent`): **10 040 321**. Даже при win rate 10% это порядка 1k бидов/с на ферму, десятки на один FE. Дерево (XGBoost/CatBoost) на таком объёме — доли миллисекунды. XGBoost в `CampaignManager` уже считается на более тяжёлом пути.
- Обучение офлайн, на `click00` или `dev02`. Хосты `nvidia00`/`nvidia01` с ноутбука не открываются и для v1 не нужны.

**Куда ставить: расчёт на каждом FE, настройки в одном месте.** Не один post-bid прокси на все ответы.

| | На каждом FE | Один синхронный post-bid |
|---|---|---|
| Где цена | Уже есть: `OpenRtbBidRequestState.cpp`, `add_number(PRICE)` после `limit_max_cpm_` | Пришлось бы заново парсить JSON, который FE только что собрал |
| Задержка | Вызов функции на редком биде | Лишний сетевой хоп при и так ~93% timeout |
| Отказ | Ошибка модели → исходная ставка | Падение ящика на денежном пути |
| Объём | Десятки бидов/с на хост | Отдельный сервис нечем загрузить |

Один «контрол» — это файл настроек и файл модели, одни на все FE. Не процесс, через который проходят bid response.

Путь Yandex в том же файле (`Response::Yandex::PRICE`) не менять.

---

## 3. Что уже известно и чего не хватает

Замер `click00`, `RImpression_recent`, `event_date = yesterday()` на 2026-11-26:

| Факт | Значение |
|---|---|
| Показы | 10 040 321 |
| `win_price == bid_price` точно | 9 889 375 (**98.5%**) |
| `win_price` ниже ставки больше чем на 2% | 22 318 |
| `win_price` выше ставки | 0 |
| `colo_id` / publishers / tags | 1 / 23 / 168 |

**Что такое `win_price`.** Это цена, которую подставила биржа, обрезанная сверху нашей ставкой. Не копия, записанная в момент бида.

Проверено на `adfe103` 2026-11-27, снято с провода:

| Что увидели | Пример |
|---|---|
| В исходящем OpenRTB-ответе в notice/pixel | буквальный `p=${AUCTION_PRICE}`, не число ставки. Источники в том же ответе: `src=adr`, `src=slt`, `src=silvermob`. URL: `https://ad.new-programmatic.com/track.png?...&p=${AUCTION_PRICE}&t=n` и `http://ad.new-programmatic.com/inst?...&p=${AUCTION_PRICE}` |
| Во входящем notice несколько секунд спустя | биржа подставила число: `&p=29.426524` (`src=adr`, vast), также `&p=50` и `&p=40` |

Дальше по коду, без развилки:

1. `ImprTrackFrontend`: параметр `p` разбирает `OpenPriceProcessor` с делителем **1000**. `p=29.426524` → `pub_imp_revenue = 0.029426524`, тип absolute, запрос помечается OpenRTB. Нечисло (`${AUCTION_PRICE}` без подстановки) в revenue не пишется.
2. `RequestInfoContainer::eval_revenues_on_impression_fin`: в доход паблишера берётся `min(доход_из_ставки, цена_из_p)`.
3. `ResearchImpressionLogger`: `win_price = этот_доход * 1000 / currency_rate`. При курсе 1 и нулевом coef `win_price` равен меньшему из ставки и `p`.

Отсюда 98.5% точных совпадений и ноль строк, где `win_price` выше ставки: на first-price биржа присылает `p` равный нашей ставке, а если пришлёт больше — `min` всё равно оставит ставку. Занижение `seatbid.bid.price` меняет и то, что вернётся в `p`, и `win_price`. Цифру «сохранили» считать по `win_price` побед можно.

`source_id` в запросе — query-параметр `src` (`/openrtb?src=adr&aid=...`). В `RImpression` его нет, в новый лог его писать обязательно.

Данных для модели сейчас нет:

- Таблицы бидов (`RBid`) в ClickHouse нет. Проигрыши не видны, есть только победы.
- В `RImpression` нет `source_id`. `colo_id` один на все строки, это не источник.
- `BidRequest.at` на FE не разбирается.

Источник в коде — `request_info.source_id` (то же значение уходит в метрики как ssp). UI режет статистику по нему.

---

## 4. Поведение на бид-пути

Последовательная цепочка ставки (не параллельно):

```text
pub_payout → ×(1 + cost_coef) = after_coef → BidPrice → sent → SSP
```

- **cost_coef** применяется в CampaignManager (`get_bid_costs_`). **BidCost выключен**: low/top всегда `after_coef`, модель BidCost цену не подменяет.
- **BidPrice** на FE режет уже `after_coef` (после `limit_max_cpm_`).
- CM отдаёт FE `pub_payout` (до coef) и `pub_ecpm` (= after_coef). В логе BidPrice три цены (OpenRTB CPM):
  - `pub_payout_price` — до cost_coef;
  - `original_price` — после cost_coef, до BidPrice;
  - `sent_price` — после BidPrice.
- Экономия cost_coef = `(pub_payout − original)/1000` по победам treated (где coef снизил).
- Экономия BidPrice = `(original − sent)/1000` по победам treated (где BidPrice снизил). Этапы считаются отдельно.

Точка изменения: только OpenRTB-ветка, сразу после расчёта `openrtb_price` и до `bid_object.add_number(PRICE)`.

`original` — ставка после cost_coef, которую FE отправил бы без BidPrice (уже после `limit_max_cpm_`), в тех же единицах, что `seatbid.bid.price` (CPM, `sum_pub_ecpm / 100`). Модель говорит в этих единицах, не во внутренних 0.01 CPM.

Порядок:

1. Есть файл-выключатель `bid_price.disable` → `off`.
2. Взять режим и процент: блок `sources[source_id]`, если он есть, иначе `default_mode` и `default_percent`. Режим `off` или процент 0 — исходная ставка, строку лога не писать.
3. Бакет. `hash(request_id) % 100 >= percent` → исходная ставка, модель не вызывать, `reason=holdout`. Хеш стабильный и одинаковый на всех FE. Не `rand` и не адрес хоста: один и тот же запрос всегда в одной группе. Процент источника не умножается на общий процент, а заменяет его.
4. `deal_id` не пустой → не менять, причина `deal`.
5. `at != 1` или `at` неизвестен → не менять, причина `not_first_price`. Не угадывать first-price.
6. Валюта пола и валюта ставки различаются → не менять, причина `currency`.
7. Модель не загружена или расчёт дольше **0.5 мс** / кинул исключение → исходная ставка, причина `no_model` или `inference_error`.
8. Иначе кандидат по режиму:
   - `shadow`: в JSON пишется `original`, в лог — оба числа.
   - `margin`: `price = min(original, model)`. Если `model >= original` — причина `kept`.
   - `optimal`: `price = model`, затем снова прогнать через `limit_max_cpm_` и потолок `original * (1 + max_uplift)`.
9. `price < bidfloor` → поднять до `bidfloor`, если `bidfloor <= original`. Иначе отправить `original`, причина `below_floor`. Ниже пола не отправлять.
10. `price <= 0` → `original`, причина `bad_price`.

Меняется только число `price` в bid object. `adm`, `nurl`, `burl` и цена рекламодателя не переписываются: клиринг подставляет биржа (`${AUCTION_PRICE}` / `{winning_price}`).

Любая ошибка — исходная ставка. Сервис не имеет права превратить бид в nobid и не имеет права задержать ответ дольше бюджета 0.5 мс.

---

## 5. Настройки (один контрол на все FE)

Три файла, одинаковые на каждом FE. Образец — `inventory_sample`: FE перечитывает их сам, рестарт для смены режима не нужен.

В RPM/бинарь код всегда есть; **по умолчанию обработка выключена**: нет `bid_price.json`
или `default_mode=off` / пустой `sources`, плюс опциональный kill-switch. Включение —
только правка JSON (и снятие `bid_price.disable`). Ops: `bid_price_ctl.sh status|off|on|init-off`.

| Файл | Смысл |
|---|---|
| `/opt/foros/server/var/run/bid_price.disable` | Есть файл → глобальный `off` (evaluate не пишет лог, цену не трогает) |
| `/opt/foros/server/etc/bid_price.json` | Режимы и потолки; нет файла → как `off` |
| `/opt/foros/server/etc/bid_price_model.bin` | Модель. Нет файла → расчёт пропускается, ставка исходная |
| `/opt/foros/server/bin/bid_price.json.example` | Образец с `default_mode=off` и пустым `sources` |

`bid_price.json`:

```json
{
  "default_mode": "off",
  "default_percent": 0,
  "max_uplift": 0.15,
  "max_shade": 0.30,
  "min_wr_ratio": 0.85,
  "shade_step": 0.05,
  "sources": {
    "adr": { "mode": "margin", "percent": 10 },
    "slt": { "mode": "shadow", "percent": 100 }
  }
}
```

`source_id` — значение `src` из `/openrtb?src=...`.

- `default_mode` и `default_percent` — **настройки по умолчанию** для любого `src` без записи в `sources`. Новые SSP подхватываются сами, без правки JSON. Для покрытия всех ставок логом: `default_mode=shadow`, `default_percent=100`.
- Блок в `sources` — только **overrides** (исключения). Заменяет оба поля для этого source. Проценты не перемножаются: у `adr` в примере 10%, даже если `default_percent` другой. Пустой `sources` = все src идут по defaults.
- `percent` — целое 0…100. Нет поля `percent` у source → берётся `default_percent`, не 100. Чтобы забрать весь source, писать `100`.
- Число вне 0…100, не число, неизвестный режим → для этой записи режим `off` и процент 0. Файл целиком при этом не отвергать: остальные source продолжают работать.
- `default_mode` остаётся `off`, пока фаза 4 не пройдена хотя бы на одном source. Общим процентом ферму не включать.
- `max_shade`: в `margin` модель не опускает ставку сильнее, чем на эту долю от `original` (0.30 = не ниже 70% исходной). Это только верхняя граница сетки recommend. Fallback, если `schedule` выключен.
- `min_wr_ratio`: кандидат отбрасывается, если predicted `P(win|price) < min_wr_ratio * P(win|original)`. Default `0.85`. Эффективный shade часто режет этот порог, а не `max_shade`. Fallback без schedule.
- `shade_step`: шаг сетки относительной цены в `recommend` (default `0.05`). Все knobs задаются в JSON / UI / API, без хардкода в горячем пути.
- `max_uplift`: в `optimal` потолок над `original`. В `margin` не используется.
- `schedule` (опционально): hour + budget-aware давление shade. TZ только `Europe/Moscow` (UTC+3).
  - `hour ∈ [peak_start_hour, peak_end_hour)` → `peak_max_shade` / `peak_min_wr_ratio` (утро, жёстче).
  - после peak: если с Billing пришёл `daily_fill_ratio` и он `< budget_catchup_fill_below` → lerp к `catchup_*` (слабее shade, добор бюджета); иначе `offpeak_*`.
  - fill неизвестен / нет daily budget → после peak только `offpeak_*`.
  `daily_fill_ratio` = CCG `today_amount / daily_budget` из `check_available_bid` (прокидывается CM → FE). `ENGINE_VERSION=2`.

Пример выше: 10% бидов `adr` в `margin`, все биды `slt` в `shadow`, остальные source выключены. Срез «часть трафика одного source» и срез «весь указанный source» задаются одним файлом.

Менять JSON на одном FE (canary), потом копировать на остальные. Поднять процент source с 10 до 100 — правка этого файла, без релиза.

Модель кладётся рядом с бинарём тем же релизом, что и код загрузки. Смена файла модели без смены режима допустима: FE подхватывает новый файл, при ошибке чтения остаётся предыдущая модель или `off` для расчёта.

---

## 6. Модель v1

Одна модель: градиентный бустинг, который уже есть в репозитории (CatBoost в тренерах или XGBoost, как `CTR::XGBoostPredictorPool`). Нейросеть на бид-пути не ставить.

Признаки, все известны в момент ответа: `source_id`, `tag_id`, размер, формат (banner/video/native), страна, тип устройства, `bidfloor`, `original`, `predicted_ctr`, `at`.

Метка: `won` из офлайн-джойна с **`RImpression`**. Единица, если `request_id` бида
нашёлся в показах после учёта лага заливки (часто 15–30+ мин), иначе ноль после grace.
Учить модель только на строках с уже проставленным `won` (не `-1`). Лог бидов — на
каждый OpenRTB-бид (или детерминированный семпл, фаза 1). Без проигрышей модель не учить.
Живой win rate с FE/`RImpression` в онлайне не строить — только отложенная витрина.

Формула ставки: перебрать несколько коэффициентов от `1 - max_shade` до `1 + max_uplift` шагом `shade_step`, для каждого оценить `P(win | price)`. Отбросить кандидатов с `P(win) < min_wr_ratio * P(win|original)`. Взять цену с максимальным `P(win) * (original - price)` при ограничении: в `margin` коэффициент ≤ 1. `original` здесь — ценность, которую кампания уже согласилась заплатить.

Пока лога бидов меньше 7 дней — модели в бою нет, режимы `margin` и `optimal` запрещены. `shadow` пишет признаки и `original`, кандидат пустой.

---

## 7. Лог и витрина

Отдельный async-лог, не в горячем ответе и не внутрь `RImpression`. Сброс пачкой, как InventorySample. Падение записи лога не влияет на ставку.

Поля строки: `event_time`, `request_id`, `source_id`, `tag_id`, `size`, `format`, `country`, `device_type`, `at`, `bidfloor`, `pub_payout_price`, `original_price`, `model_price`, `sent_price`, `mode`, `percent`, `bucket`, `reason`, `engine_version`, `won` (заполняет джойн, не FE).

`bucket`: `treated` или `holdout`. `percent` — процент, который действовал на этот source в момент бида.

`reason`: `off`, `holdout`, `shadow`, `kept`, `shaded`, `raised`, `deal`, `not_first_price`, `currency`, `below_floor`, `bad_price`, `no_model`, `inference_error`.

Куда: SyncLogs → `click00.default.bid_price_events`, TTL **60 дней**.

Джойн победы (офлайн): `won = 1` только если `request_id` есть в
**`default.RImpression`** (канонический лог показов; не `RImpression_recent`).
`bid_price_wins` (Track nurl/imp) **не** ставит `won=1` сам — он завышает победы
(пример `buz` 2026-12-09: ~53k ₽ «экономии» vs ~2.2k по RImpression).

Скрипт `bin/bid_price_won_join.sh`: confirm из RImpression; demote ghost `won=1`
без RImpression; `won=0` после grace **180 мин**. UI считает деньги/WR напрямую
по наличию в RImpression. Ремонт истории: `bin/bid_price_won_repair.sh`.

`RImpression` опаздывает на **15–30+ минут**. Свежие строки — `won=-1` /
«ещё нет сверки»; проигрыш (`won=0`) после grace без показа.

Писать строки только по source, у которых режим не `off` и процент > 0. И treated, и holdout: иначе не с чем сравнить win rate.

Объём. Если OpenRTB-бидов такого source на хост **≤ 500/с** — писать 100% его treated и holdout. Если больше — писать детерминированный 10% отдельным хешем (`hash(request_id + ":log")`), плюс счётчики 100%. Хеш лога не совпадает с хешем бакета: иначе 10% оптимизации можно случайно вычеркнуть из лога. Решение бакета применяется ко всем бидам, семплится только запись.

---


### 7.1 Быстрый win-лог `BidPriceWin` (контроль выкупа)

`RImpression` не трогаем. Для реакции на выкуп — отдельный тонкий лог с Track.

| | `BidPriceEvent` (бид, FE) | `BidPriceWin` (выкуп, Track) |
|---|---|---|
| Когда | OpenRTB bid response после evaluate | OpenRTB notice/imp с absolute `p` |
| Обязательные поля | `request_id`, `original_price`, `sent_price` | `request_id`, `win_price` (CPM) |
| Ещё | `source_id`, mode/bucket/reason, `at`, `engine_version` | `source_id`, `engine_version` |
| Объём | только source с mode≠off | только OpenRTB + `RT_ABSOLUTE` |
| TTL CH | **60 дней** | **60 дней** |
| Out | `FCGIRtbServer/Out/BidPriceEvent.ram` | `FCGITrackServer/Out/BidPriceWin.ram` |

`engine_version` — константа `BidPrice::ENGINE_VERSION` (сейчас `1`). Поднимать при смене контракта решения/признаков.

Нагрузка на CH: win-строка ~5 полей, без URL/geo/каналов. Не писать Google/Yandex/share-price. Kill-switch: `/opt/foros/server/var/run/bid_price_win.disable`.

Джойн (`bid_price_won_join.sh`): `won=1` только из `RImpression`; demote ghost;
`won=0` после grace **180 минут**. Cron: `*/5 * * * * root ...`.
`bid_price_wins` — тонкий сигнал / `win_price`, не источник денежной метки won.

UI для ₽ и win rate сканирует `bid_price_events` ∩ `RImpression` по `request_id`.


## 8. UI

Минимальная страница на `adbe05`, порт **3091**. Порт **3080** занят инвентарём, его не трогать. Браузер в ClickHouse не ходит: тонкий BFF читает только витрину. Доступ по VPN, без логина, как у инвентаря. Язык русский.

Один экран:

1. Период: сегодня / вчера / 7 дней. По умолчанию вчера.
2. Фильтр источника (`source_id`) и режима.
3. Карточки: бидов treated/holdout, ставка изменена; средние CPM трёх этапов (`pub_payout` / after_coef / sent); экономия и доплата **cost_coef**; экономия и доплата **BidPrice**; win rate treated/holdout; ошибки.
4. Таблица по `source_id`: те же числа, режим, процент. Рядом две колонки win rate: treated и holdout.
5. Таблица ошибок: `reason` и количество. `kept`, `shadow` и `holdout` — не ошибки.
6. Кнопка «Скачать CSV» текущей таблицы.

Экономия BidPrice = Σ`(original_price - sent_price)/1000` по `treated`+`won=1` и `sent < original`.
Экономия cost_coef = Σ`(pub_payout_price - original_price)/1000` по `treated`+`won=1` и `original < pub_payout`.
Доплаты — зеркально, где этап поднял цену. BidCost выключен, его карточек нет.

Пока джойн `won` не готов, карточки экономии показывают «ещё нет сверки с показами», а не ноль.

---

## 9. Этапы

Каждый этап заканчивается проверкой. Не начинать следующий, если проверка не сошлась. Релиз FE — canary `adfe103`, затем ферма по `docs/RTB_RELEASE.md`. `CampaignManager`, nginx, Track, Action не рестартовать.

### Фаза 0. Замеры, без кода в ответе

Сделать:

1. На `adfe103` снять с `http://127.0.0.1:10277/metrics` за 30 с: OpenRTB RPS и число ответов со ставкой (не nobid). Повторить на `adfe100` и `adfe200`.
2. На одном живом OpenRTB-запросе к canary посмотреть сырой JSON: есть ли `at`, `imp.bidfloor`, `imp.bidfloorcur`, `imp.pmp`.
3. Путь `win_price` уже снят, повторять раскопку не нужно (§3). Оставшаяся проверка фазы 0 — только доля `at=1` по живым телам `/openrtb` на canary: 200 запросов, посчитать `at=1`, `at=2`, поле отсутствует.
4. Записать долю `at` в конец этого файла одной строкой.

Проверка:

- Есть три числа RPS и доли `at`.
- `margin` и `optimal` по-прежнему нельзя включать на source, пока у него доля `at=1` не больше нуля. `win_price` для экономии использовать можно: это `min(ставка, p)` из notice.

Тест: не нужен, кода нет.

### Фаза 1. Разобрать `at` и писать shadow-лог, ставку не менять

Сделать:

1. Сохранить `BidRequest.at` в контексте запроса. Нет поля → значение «неизвестно», не 1 и не 2.
2. Включить лог §7 в режиме, который всегда пишет `sent_price = original_price`. Модель не загружать.
3. Выключатель `bid_price.disable` с первого коммита.
4. Прогнать на canary.

Проверка на canary через 15 минут:

- В логе есть строки, `sent_price = original_price` у всех.
- Доля `at=1` посчитана отдельно от «неизвестно».
- Ошибки `FCGIRtbServer.error` без нового всплеска.
- p99 времени `/openrtb` не вырос больше чем на 1 мс относительно замера до выкладки (метрики того же порта 10277).
- Nobid и Google/Yandex ответы не изменились: сравнить фикстуру теста фронта до и после.

Тест:

- Юнит: пустой `at` не становится 1; `deal_id` даёт `reason=deal` и ту же цену; выключатель гасит лог расчёта.
- Фикстура OpenRTB из `BiddingFrontendCoreTest`: тело ответа со ставкой совпадает с прогоном без этой правки.

Стоп: если p99 вырос больше чем на 1 мс — выключить файлом `bid_price.disable`, не катить на ферму.

### Фаза 2. Джойн с показами и витрина

Сделать:

1. Заливка лога в `bid_price_events`.
2. Джойн `won` по `request_id` против **`bid_price_wins`** каждые 1–5 мин (grace ~10 мин). `RImpression` — опциональный fallback, настройки RImpression не менять.
3. UI §8 на `adbe05:3091` (или `adbe00:3091`, если `adbe05` недоступен) в режиме чтения. Пока режима `margin` нет, карточка «сохранили» пустая с подписью, таблица источников и ошибок уже живая. Win rate за «сегодня» может быть неполным из‑за лага показов — смотреть «вчера».

Проверка:

- Число строк за час на canary сходится с счётчиком бидов FE ±2%.
- `won=1` не больше числа показов этого источника за тот же час (по `RImpression`).
- UI открывается, период «вчера» не падает на пустой таблице, ошибка CH копируется текстом.
- Запрос UI не сканирует сырой `RImpression`, только витрину и `bid_price_events` (уже с проставленным `won`).

Тест: один запрос BFF на пустой день возвращает нули и текст «нет данных», не 500.

### Фаза 3. Обучение и shadow-расчёт

Сделать только если фаза 0 подтвердила, что `win_price` — цена клиринга, и в логе ≥ 7 дней, и доля `at=1` у выбранного источника > 0.

1. Учить модель §6 только на строках `at=1`, без сделок.
2. Положить файл модели на canary. В JSON этому source поставить `shadow` и `percent=100`, чтобы считать все его биды и цену пока не менять.
3. В лог пишется `model_price`, в JSON по-прежнему `original`.

Проверка за сутки canary:

- `sent_price = original_price` у 100% строк.
- Доля `inference_error` + `no_model` < 0.1% бидов источника.
- Время расчёта в логе: p99 ≤ 0.5 мс. Нет такого поля — добавить его в лог до включения.
- На отложенной половине дня модель не предлагает цену ниже пола чаще чем в 5% случаев. Чаще — поднять `max_shade` ограничение или не включать `margin`.

Тест: битый файл модели → ставка исходная, процесс FE жив. Юнит режимов из §4 на таблице случаев (ниже / выше / пол / сделка / `at=2` / ошибка модели).

### Фаза 4. Режим `margin` на доле одного источника

Вход: фаза 3 зелёная, источник first-price, в shadow кандидат ниже `original` хотя бы на 5% бидов (иначе экономить нечего).

Сделать:

1. В JSON canary один source, например `adr`: `mode=margin`, `percent=10`. Остальные без блока, `default_mode=off`.
2. Держать сутки. Контроль — holdout этого же source (90%), не другой source.

Проверка, treated против holdout того же source:

- Доля treated ≈ 10% ± 2 п.п.
- Win rate treated не ниже holdout больше чем на **5% относительных**.
- Средний `win_price` побед treated ниже holdout.
- Ошибок `below_floor` / `bad_price` / `inference_error` < 0.1% treated.
- В выборке 100 treated-ответов canary ставка ≥ пола и ≤ исходной. У holdout ставка равна исходной.

Не сошлось: поставить этому source `percent=0` в JSON, не ждать релиза. Разобрать, не катить.

Сошлось: тот же JSON на остальные FE по одному хосту, после каждого — те же пункты за 15 минут. Поднимать процент этого source ступенями 10 → 25 → 50 → 100, на каждой ступени те же пункты за сутки. Другой source включать отдельной записью со своим процентом, не через `default_percent`.

Тест: юнит `margin` — модель выше исходной оставляет исходную; модель ниже пишет min, но не ниже пола и не ниже `original * (1 - max_shade)`.

### Фаза 5. Режим `optimal`

Только на источнике, который прожил в `margin` 7 дней и прошёл проверку фазы 4.

1. Поднять `max_uplift` сначала до **0.05**, не до 0.15.
2. Сутки на canary.

Проверка:

- Доля ставок выше `original` объясняется логом (`reason=raised`), и ни одна не выше `limit_max_cpm_` и `original * (1 + max_uplift)`.
- Win rate не обязан вырасти, но цена победы не выше исходной ценности: средний `sent_price` побед ≤ средний `original` побед этого источника за контрольный день, либо прирост показов покрывает доплату (доплата на победах < прирост числа побед × средний `original`). Если нет — вернуть `margin`.
- Карточка UI «потратили сверху» сходится с суммой по логу ±1%.

Тест: юнит `optimal` — ставка выше потолка обрезается; `limit_max_cpm_` применяется к новой цене, не только к исходной.

---

## 10. Тесты, которые должны быть до canary

| Случай | Ожидание |
|---|---|
| `off` и файл disable | JSON-цена как раньше, модель не вызывается |
| `shadow` | В логе две цены, в JSON исходная |
| `margin`, модель ниже | В JSON меньшая, не ниже пола и не ниже shade-пола |
| `margin`, модель выше | В JSON исходная, `reason=kept` |
| `optimal`, модель выше | В JSON выше, не выше uplift и не выше max cpm аккаунта |
| `at` пустой или 2 | Цена исходная, `reason=not_first_price` |
| Сделка | Цена исходная, `reason=deal` |
| Модель бросила исключение | Цена исходная, ответ 200 с бидом, не nobid |
| Yandex-ветка того же файла | Цена не изменилась |
| `percent=0` или режим `off` | Цена исходная, модель не вызывается |
| `percent=100` | Бакет treated у всех request_id |
| `percent=10`, 10k разных request_id | Treated 8–12% |
| Тот же request_id дважды | Один и тот же бакет |
| У source свой percent, у остальных default | Считается percent source, default не умножается |
| `margin` и бакет holdout | Цена исходная, `reason=holdout` |

Команда стиля после правок C++: `git diff --check`. Сборка и узкий тест фронта — по правилам репозитория. Если тест не запустился локально, написать почему и прогнать его на `dev02` до canary.

---

## 11. Не делать

- Синхронный HTTP/gRPC в расчёте ставки.
- Один ящик, через который проходят все bid response.
- Включение `margin` или `optimal` на second-price и на сделках.
- Семпл или запись лога внутри формирования JSON дольше сброса в буфер.
- Правка Google, Yandex, Adfox, DAO, AdJson.
- `yum` на ферму и рестарт `CampaignManager` из-за этой задачи.
- Цифра «сохранили» по всем бидам, а не по treated-победам.
- Случайный бакет (`rand`, время, номер FE). Только стабильный хеш `request_id`.
- Общий `default_percent` на ферму до того, как один source прошёл фазу 4.
- Нейросеть и GPU.

---

## 12. Приёмка

- [ ] `win_price` — `min(ставка, p)` из notice, макрос в ответе не заменён нашим числом (§3).
- [ ] На first-price OpenRTB, source в `margin` и бакет treated: ставка в ответе ≤ исходной, ≥ пола, сделки не тронуты. Holdout того же source не изменён.
- [ ] Процент задаётся на source и отдельно общим `default_percent`. Свой процент source заменяет общий, не умножается.
- [ ] `at != 1` не меняется.
- [ ] Ошибка модели не меняет ставку и не роняет FE.
- [ ] p99 `/openrtb` на canary в пределах +1 мс.
- [ ] UI на `adbe05:3091` показывает по источникам: сохранено на победах, доплата, ошибки по `reason`.
- [ ] Выключатель одним файлом возвращает исходные ставки без рестарта.
- [ ] Yandex/Google фикстуры цен не изменились.

---

## Phase 0 results (2026-11-27)

RPS 30s: adfe103 openrtb=4035.8 bid=22.43; adfe100 openrtb=3849.9 bid=16.90; adfe200 openrtb=3090.9 bid=1.83. Live sample: `at`/`imp.bidfloor`/`imp.bidfloorcur` present, `imp.pmp` sometimes. at share n=5000 canary bodies: at=1 99.84%, at=2 0.16%, missing 0%.
