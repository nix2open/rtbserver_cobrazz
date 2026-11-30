# Триггеры `adpos` / `rtbadpos*` и `rtbinstl`

FE читает OpenRTB:

- `imp.banner.pos` / `imp.video.pos` — AdCOM Placement Positions
- `imp.instl` — interstitial / full-screen impression flag

и кладёт page keywords.

## `banner.pos` / `video.pos` → `rtbadpos…`

На каждое известное значение pos эмитятся две формы (как у `ssptagid` / video placement):

| Форма | Пример (`pos = 7`) |
|---|---|
| без source | `rtbadposfullscreen` |
| с source | `rtb{source}adposfullscreen` (напр. `rtbbetweenadposfullscreen`) |

| `pos` | Keyword value | Токен без source |
|---:|---|---|
| 0 | `unknown` | `rtbadposunknown` |
| 1 | `abovethefold` | `rtbadposabovethefold` |
| 2 | `locked` | `rtbadposlocked` |
| 3 | `belowthefold` | `rtbadposbelowthefold` |
| 4 | `header` | `rtbadposheader` |
| 5 | `footer` | `rtbadposfooter` |
| 6 | `sidebar` | `rtbadpossidebar` |
| **7** | **`fullscreen`** | **`rtbadposfullscreen`** |
| 8 | `partialscreen` | `rtbadpospartialscreen` |
| 9 | `topleft` | `rtbadpostopleft` |
| 10 | `topright` | `rtbadpostopright` |
| 11 | `framecontent` | `rtbadposframecontent` |
| 12 | `doublebox` | `rtbadposdoublebox` |
| 13 | `doubleboxbg` | `rtbadposdoubleboxbg` |
| 14 | `bottomleft` | `rtbadposbottomleft` |
| 15 | `bottomright` | `rtbadposbottomright` |
| 16 | `lshape` | `rtbadposlshape` |
| 17 | `reversedlshape` | `rtbadposreversedlshape` |

Неизвестное / out-of-range значение мапится на `unknown` (как video placement).

**Важно:** fullscreen в протоколе — **`pos = 7`**, не `5` (`5` = footer). В OpenRTB 2.5 и AdCOM 1.0 это совпадает.

Keyword эмитится только если pos реально пришёл: есть banner object (default pos `"0"`, если SSP не прислал) или непустой `imp.video.pos`.

## Как писать триггер в канале (page / type P)

### UI

```text
adpos<>fullscreen
adpos<>abovethefold
```

### Явное keyword (API / bulk)

```text
rtbadposfullscreen
rtbadposabovethefold
```

Source в триггере лучше не указывать — сработает source-less форма с FE.

## `imp.instl` → `rtbinstl`

При `imp.instl = 1` (true) FE эмитит:

| Форма | Токен |
|---|---|
| без source | `rtbinstl` |
| с source | `rtb{source}instl` |

Это ортогонально `pos`: SSP может прислать `instl=1` без `pos=7`, и наоборот. Для mobile fullscreen interstitial надёжнее таргетить **оба**:

```text
rtbadposfullscreen
rtbinstl
```

(или OR в expression канала — в зависимости от того, насколько SSP заполняет поля.)

## Visibility (без изменений)

Как и раньше, `pos` ещё влияет на `tag_visibility`:

- `1` (ATF) → 100
- `3` (BTF) → 0
- остальное → -1

## Проверка

После выкладки: debug/trace keywords на bid request с `"banner":{"w":320,"h":480,"pos":7}` и `"instl":1` — должны появиться `rtbadposfullscreen` и `rtbinstl`. Hits канала → `stat.channelinventory`.
