# ТЗ: закупка по CPC (Target CPC / арбитраж CPC↔CPM)

**Статус:** анализ + ТЗ для реализации ИИ-агентом  
**Дата:** 2026-11-24 (обновлено 2026-11-30: комиссии adv/CCG без UI/DB)  
**Контекст:** живая DSP Genius Desk (`rtbserver_cobrazz` / ветка `modern`)  
**Связанное:** CTR-предиктор (`CTRProvider`), BidCostPredictor, BillingServer, `docs/SPEND_PACING_ROLLOUT.md`

---

## 1. Цель

Сделать **Target CPC** закупку для рекламодателя:

- рекламодатель задаёт и платит **target CPC** (за клик);
- SSP оплачивается **по CPM**; ставка = **eCPM = f(target CPC, CTR, controller, commissions)**;
- платформа **генерирует маржу** и удерживает rolling eCPC ниже target с запасом;
- при отклонении eCPC — **догон дешёвыми показами**;
- **уже существующие комиссии** (рекламодатель + стратегия/CCG) применяются к CPC **так же, как к CPM**, без новых полей UI/DB.

> В ядре уже есть `CR_CPC` и `adapt_cost`. Не изобретать CPC и не дублировать commission waterfall.

---

## 2. As-is: что уже есть в коде

### 2.1 Типы ставок

`CampaignSvcs/CampaignCommons/CampaignTypes.hpp`:

| `CCGRateType` | Символ | Charge рекламодателю | Bid к SSP |
|---|---|---|---|
| `CR_CPM` | `M` | impression (`imp_revenue`) | stored `ecpm_` |
| `CR_CPC` | `C` | click (`click_revenue`) | runtime `CPC × CTR × ECPM_FACTOR` |
| `CR_CPA` | `A` | action | спец. eCPM |
| `CR_MAXBID` | `B` | follows pub cost + commission | BidCost LOW shading |

`ECPM_FACTOR = 100000`. OpenRTB `price ≈ pub_ecpm / 100`.

### 2.2 Формула eCPM для CPC (уже работает)

```text
click_sys_revenue = adapt_cost(CPC, ccg_commission)   # net of commissions
eCPM_internal     = click_sys_revenue × CTR × 100000
```

Файлы: `CampaignSelector.cpp`, `CampaignConfig.hpp` (`use_ctr()` ⇔ `CR_CPC`),  
`CampaignConfigSource.cpp` (~755–759).

### 2.3 Комиссии as-is (общие для CPM и CPC) — **без UI/DB изменений**

Комиссии уже загружаются и применяются **rate-type-agnostic**. Для CPC меняется только **событие charge** (click вместо impression), не waterfall.

#### Где лежат в БД (уже есть)

| Уровень | БД / поле | Runtime | Смысл |
|---|---|---|---|
| Рекламодатель (Account) | `Account.commission` ← `ga.commission` | `AccountDef::commision` / `adv_commission()` | adv commission |
| Self-service / agency | `jac.self_service_commission` | `self_service_commission` | platform take |
| Media fee | `ga.media_handling_fee` | `media_handling_fee` | ужимает adapt_cost |
| Стратегия (CCG) | `cmp.commission` ← CCG/campaign commission | `Campaign::commision` | CCG margin |
| Publisher | pub account `commision` | `pub_commission` | cut из pub revenue |
| Flags | account flags | `GROSS`, `INVOICE_COMMISION`, `AGENCY_PROFIT_BY_PUB_AMOUNT` | schema #1/#2 |

Загрузка: `CampaignConfigDBSource.cpp` (`get_accounts`, `query_campaigns_`).  
**Новых колонок для CPC не требуется.** UI, который уже умеет выставлять комиссии на аккаунте/стратегии для CPM, автоматически кормит CPC.

#### Единый `adapt_cost` (bid capacity)

`CampaignConfig.hpp::AccountDef::adapt_cost(cost, ccg_commision)`:

```text
cost
  × (1 − media_handling_fee)          # если задан
  × (1 − ccg_commission)              # стратегия
  × (1 − adv_commission)              # schema #1 (fixed price) — Target CPC
  OR / (1 + adv_commission)           # schema #2 (agency_profit_by_pub_amount)
  / (1 + self_service_commission)
= net cost capacity
```

Применение сегодня:

| Rate | Вход в `adapt_cost` | Результат |
|---|---|---|
| CPM | config eCPM | `campaign->ecpm_` (net) |
| **CPC** | **`click_revenue` (target CPC)** | **`click_sys_revenue`** (net) → eCPM = net×CTR×ECPM_FACTOR |

То есть **комиссии рекламодателя и стратегии уже уменьшают CPC-ставку в аукционе** тем же путём, что CPM.

#### Billing / logging (charge path)

| Событие | Rate | Gross amount | Комиссии |
|---|---|---|---|
| Impression confirm | `CR_CPM` / `CR_MAXBID` | `imp_revenue` | CCG + adv schema (`co_confirm_amounts_`) |
| **Click confirm** | **`CR_CPC`** | **`click_revenue`** | **тот же блок** (~5021–5071) |
| Log / RIM | any | `adv_revenue.click` / `.impression` | `calculate_adv_billing_amounts` + `adv_commission` |

Ключевые файлы:

- `CampaignManagerCore.cpp` — `co_confirm_amounts_` (CPM→imp, CPC→click, одни commission formulas)
- `CampaignManagerLogAdapter.cpp` — `adv_revenue.click = click_revenue`, затем billing amounts
- `CampaignBilling.cpp` — schema #1/#2
- `RequestInfoContainer.cpp` — `eval_revenues_on_impression` (пересчёт с win price)

#### Schema для product CPC

| Schema | Когда | Для Target CPC |
|---|---|---|
| **#1 fixed price** | `!agency_profit_by_pub_amount` и не MAXBID | **Да — default.** Adv платит fixed CPC; profit = adv − pub |
| **#2 pub-driven** | `AGENCY_PROFIT_BY_PUB_AMOUNT` или `CR_MAXBID` | **Не использовать** для product Target CPC (это cost-plus) |

`make_adv_billing_calculation_flags`: schema #2 **только** если flag аккаунта **или** `CR_MAXBID`.  
Чистый `CR_CPC` + schema #1 → комиссии работают как у fixed CPM.

#### Вывод по комиссиям

1. **UI/DB для комиссий менять не нужно** — те же поля аккаунта и стратегии.
2. Переключение CCG на `rate_type=CPC` автоматически тащит `cmp.commission` и account commissions в CPC path.
3. Новый guard / Target CPC controller **обязан** считать P&L через **`adapt_cost` + существующий billing**, без параллельной формулы «CPC − margin» в обход комиссий.
4. Регрессия: CPM CCG с теми же commission knobs не должен менять поведение.

### 2.4 Деньги: асимметрия demand/supply

| Сторона | Когда | Сумма |
|---|---|---|
| Demand | click | `click_revenue` (= target CPC), затем commission accounting |
| Supply | impression / win | clearing CPM/1000 (± pub commission, cost_coef) |

### 2.5 Существующие предохранители (недостаточны для арбитража)

Budget/pacing, BidCost (MAXBID-centric), `min_ctr_goal` / CTROptimizer, `max_cpm`, `max_pub_share`.  
**Нет** hard guard `net_CPC×CTR ≥ win×(1+margin)` и нет Target CPC feedback.

---

## 3. Проблема

1. Операционно доминирует CPM; CPC без safety rails.
2. Cashflow gap: SSP на impression, adv на click.
3. CTR error / комиссии могут сделать «сырой» CPC×CTR убыточным vs win.
4. Нет reserve expected spend на win.
5. Нет Target CPC feedback (догон дешёвым).
6. Риск при доработках — **сломать единый commission path** отдельной формулой.

---

## 4. Target model

### 4.1 Продуктовая семантика

- `CCGRate.rate_type='CPC'`, `cpc` = **target CPC**, `cpm=0`.
- Charge за клик = target CPC (gross); net capacity = `adapt_cost(target_cpc, ccg_commission)`.
- SSP — только CPM.
- Два runtime-режима одного `CR_CPC` (не два rate_type):
  - **Simple CPC** — flags off (как сейчас, комиссии уже внутри `adapt_cost`);
  - **Target CPC** — guard + controller on (маржа + догон).

MAXBID (`CR_MAXBID`) — отдельный продукт (cost-plus), не CPC.

### 4.2 Bid-time inequality (обязательный guard)

```text
ctr_safe     = predicted_ctr × ctr_safety_factor
exp_adv_net  = adapt_cost(target_cpc, ccg_commission) × ctr_safe
               # УЖЕ включает adv + CCG + self_service + media fee

exp_ssp_cost = predicted_win_per_imp × (1 + tag.cost_coef)
               # (+ self_service/colo на pub side — как в LogAdapter/RIM)

require:
  exp_adv_net ≥ exp_ssp_cost × (1 + min_arbitrage_margin)
```

**Запрещено** в guard писать `target_cpc × (1 − margin)` без `adapt_cost` — иначе комиссии аккаунта/стратегии «выпадут».

### 4.3 Контракт БД / UI: CPC value (не комиссии)

| Объект | Таблица | Поле | CPC |
|---|---|---|---|
| Ставка | **`CCGRate`** | `rate_type` | `'CPC'` |
| Ставка | **`CCGRate`** | **`cpc`** | target CPC, major units |
| Ставка | **`CCGRate`** | `cpm`/`cpa` | `0` |
| Указатель | **`CampaignCreativeGroup.ccg_rate_id`** | FK | актуальный `CCGRate` |

**Валюта `cpc`:** валюта advertiser `Account.currency_id` (у `CCGRate` своего `currency_id` нет).  
UI **не** конвертирует в USD/system.

**Комиссии в UI/DB:** без изменений — те же экраны/поля, что для CPM:

- account commission / self_service / media fee;
- strategy (CCG) `commission`.

Write-path ставки:

```text
INSERT CCGRate(rate_type='CPC', cpc=..., cpm=0, cpa=0)
UPDATE CampaignCreativeGroup SET ccg_rate_id = <new>
```

### 4.4 Target CPC controller (eCPC feedback + догон)

| Символ | Формула |
|---|---|
| `target_cpc` | `CCGRate.cpc` |
| `adv_net_cpc` | `adapt_cost(target_cpc, ccg_commission)` |
| `realized_ecpc` | `sum(ssp_imp_cost) / max(clicks, ε)` |
| `target_ecpc_max` | `adv_net_cpc × (1 − min_arbitrage_margin)` |
| `ecpc_error` | `realized_ecpc − target_ecpc_max` |

При `error > 0` (дорого относительно таргета): `controller_k → k_min` + catch-up filter  
`exp_ssp_cost / ctr_safe ≤ target_ecpc_max × catchup_factor` (default 0.9).

Billed CPC на click **не меняется** (всегда `target_cpc`); меняются только bid / eligibility.  
Комиссии на confirm/click — существующий path (§2.3).

Паттерн реализации: рядом с `CTROptimizer` в BillingServer; CM применяет `k` и filter.

### 4.5 Инварианты комиссий для агента

1. Не добавлять поля commission «для CPC» в UI/DB.
2. Не копипастить waterfall — только `adapt_cost` / `calculate_adv_billing_amounts` / `co_confirm_amounts_`.
3. Unit-тест: одинаковые `adv_commission` + `ccg_commission` на CPM и CPC дают согласованный net (CPC net = adapt_cost(cpc); CPM net = adapt_cost(ecpm path)).
4. Schema #1 для Target CPC; не форсировать schema #2.
5. `invoice_commision` / `cost_is_gross` на click confirm — как сейчас в `co_confirm_amounts_` для `CR_CPC`.

---

## 5. Work packages

### WP0 — Flags (default off)

| Параметр | Default | Смысл |
|---|---|---|
| `enable_cpc_arbitrage_guard` | `false` | hard guard §4.2 |
| `enable_target_cpc_controller` | `false` | feedback §4.4 |
| `ctr_safety_factor` | `0.85` | дисконт CTR |
| `min_arbitrage_margin` | `0.10` | поверх **net** (после adapt_cost) |
| `cpc_bid_cap_mode` | `reject`/`cap` | |
| `cpc_use_bidcost_cell` | `LOW` | |
| `cpc_max_cpm_bid` | optional | |
| `cpc_expected_spend_reserve` | `true` | |
| `cpc_reserve_ttl_sec` | `3600` | |
| `cpc_ecpc_band` | `0.05` | |
| `cpc_controller_k_min/max` | `0.4` / `1.0` | |
| `cpc_catchup_factor` | `0.9` | |
| `cpc_explore_budget_share` | `0.10` | |
| `cpc_controller_min_clicks` | `10` | |

### WP1 — Bid-time guard

`CampaignSelector` / `CampaignManagerCore`: inequality на базе **`adapt_cost`**, не raw CPC. Логировать ctr, exp_adv_net, commissions snapshot (ccg/adv/ss), exp_ssp, margin.

### WP2 — BidCost shading для CPC

Outbound = `min(eCPM_ctr×k, BidCost, max_affordable, max_cpm)`.

### WP3 — Budget reserve

Reserve on win / settle on click (`click_revenue`) / release TTL. Confirm click — существующий commission block.

### WP4 — CTR policy

Safety factor, cold-start explore, `min_ctr_goal`, без обхода `adapt_cost`.

### WP5 — Комиссии: зафиксировать reuse (без UI/DB)

Чеклист для PR:

- [ ] Guard/controller вызывают `adapt_cost(target_cpc, campaign->commision)`.
- [ ] Click confirm остаётся в `co_confirm_amounts_` с `CR_CPC` (не новый billing path).
- [ ] LogAdapter/RIM по-прежнему считают click billing через `calculate_adv_billing_amounts`.
- [ ] Нет новых DB columns / UI форм для commission.
- [ ] Тест: CCG CPC + non-zero account commission + non-zero CCG commission → bid eCPM и confirm amount согласованы с CPM-семантикой net.

### WP6 — Monitoring / kill-switch

`arb_pnl`, `realized_ecpc`, `ecpc_vs_target`, `controller_k`, `catchup_mode`; pause на kill_band.

### WP7 — UI product (только rate_type CPC)

Разрешить Target CPC через `CCGRate`; комиссии — существующие контролы. Показ `realized_ecpc` / margin.

### WP8 — Target CPC controller

`CPCOptimizer` в Billing + apply в CM (§4.4).

---

## 6. Поток

```text
OpenRTB bid request
  → CTR predict
  → Billing: budget + controller_k / catchup
  → net_cpc = adapt_cost(target_cpc, ccg_commission)   # adv+CCG+ss+fee
  → eCPM0 = net_cpc × ctr_safe × ECPM_FACTOR × controller_k
  → guard: eCPM0 vs win×(1+margin)
  → catch-up filter if needed
  → bid / win → reserve; ssp_cost в rolling eCPC
  → click → charge target_cpc + existing commission accounting
  → settle reserve; update realized_ecpc
```

---

## 7. Фазы

0. Spec (этот документ).  
1. Guard + BidCost (canary, commission reuse tests).  
2. Reserve.  
3. Target CPC controller.  
4. Monitoring + UI rate_type + runbook.

Откат: flags off. CPM и commission UI не трогать.

---

## 8. Тест-план (комиссии — обязательно)

| Кейс | Ожидание |
|---|---|
| CPC + `ccg_commission=0`, `adv_commission=0` | eCPM = cpc×ctr×ECPM_FACTOR (sys) |
| CPC + `ccg_commission=0.1` | `click_sys_revenue` = adapt_cost; eCPM ниже на ~10%+cascade |
| CPC + account `adv_commission` schema #1 | net как у CPM adapt_cost |
| CPC + `self_service_commission` | net / (1+ss) |
| Click confirm CPC + commissions | тот же `co_confirm_amounts_` path, что сейчас |
| CPM CCG regression | bit-identical при CPC flags off |
| Guard с commissions | inequality на net, не на gross CPC |
| Catch-up | billed CPC = target; commissions unchanged on click |

---

## 9. Acceptance

1. Flags off → legacy CPM/CPC behavior bit-identical.  
2. Guard/controller on → bids уважают §4.2 с **adapt_cost**.  
3. Комиссии adv + CCG применяются к CPC **без новых UI/DB полей**.  
4. Click charge = `CCGRate.cpc`; commission accounting = существующий path.  
5. Target CPC controller догоняет eCPC без смены billed CPC.  
6. Метрики + kill-switch.  
7. `git diff --check`; unit-тесты комиссий зелёные.

---

## 10. Runbook

1. `CCGRate(rate_type='CPC', cpc=<target в валюте Account>)` → `ccg_rate_id`.  
2. Комиссии — **как для CPM** (account + strategy), ничего нового в UI.  
3. Canary: guard → controller.  
4. Смотреть `realized_ecpc` vs target, margin после комиссий, fill rate.

Если eCPC выше таргета: catch-up / catchup_factor / margin; **не** поднимать billed CPC «чтобы починить eCPC» без продуктового решения.

---

## 11. Карта файлов

| Задача | Путь |
|---|---|
| Rate types | `CampaignSvcs/CampaignCommons/CampaignTypes.hpp` |
| `adapt_cost`, commissions | `CampaignSvcs/CampaignManager/CampaignConfig.hpp` |
| click_sys_revenue | `CampaignSvcs/CampaignManager/CampaignConfigSource.cpp` |
| eCPM CPC | `CampaignSvcs/CampaignManager/CampaignSelector.cpp` |
| Confirm + commissions | `CampaignManagerCore.cpp` (`co_confirm_amounts_`) |
| Billing schemas | `CampaignBilling.cpp`, `CampaignBillingAccount.cpp` |
| Log revenues | `CampaignManagerLogAdapter.cpp` |
| RIM settle | `RequestInfoSvcs/.../RequestInfoContainer.cpp` |
| DB load commissions | `CampaignConfigDBSource.cpp` |
| CTR / BidCost / Billing | CTRProvider*, BidCostProvider*, BillingContainer*, CTROptimizer* |

---

## 12. Out of scope

Новая ML CTR; CPA optimizer; новые commission fields; смена OpenRTB; farm-wide rollout без canary.

---

## 13. Коммиты (рекомендуемый порядок)

1. knobs (default off)  
2. guard на `adapt_cost` + BidCost  
3. tests: inequality + **commission parity CPC/CPM**  
4. reserve  
5. Target CPC controller  
6. metrics / kill-switch  
7. docs after canary  

---

## 14. Резюме

**Комиссии рекламодателя и стратегии уже работают для CPC** через `adapt_cost` и click-confirm — **тех же полей БД/UI, что и для CPM**. Спека требует:

1. не трогать commission UI/DB;  
2. весь новый Target CPC / guard считать от **net = adapt_cost(target_cpc)**;  
3. billed path оставить существующим;  
4. добавить guard + eCPC-controller + reserve для маржи и догона.

Продукт: один `CR_CPC` + flags (Simple vs Target CPC), не отдельный rate_type «CPC max margin».
