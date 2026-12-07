# Bid price UI

Спека: `docs/BID_PRICE_SPEC.md` §8. Порт **3091**.

## Хост

Канонически — `adbe05:3091`. На момент фазы 2 `adbe05` **недоступен по SSH**
(`docs/CLUSTER_ACCESS_MATRIX.md`: user/root denied). Поэтому BFF поднят на
**`adbe00:3091`** (тот же VPN/кластер, ClickHouse `click00` рядом). Когда появится
доступ к `adbe05` — перенести unit и `/opt/bid-price-ui` туда.

## Деплой (adbe00)

```bash
# с ноутбука
tar czf /tmp/bid-price-ui.tgz -C services/bid-price-ui backend deploy
scp -i ~/kk1 -o IdentitiesOnly=yes /tmp/bid-price-ui.tgz nikolay_fedorenko@adbe00:/tmp/
ssh -i ~/kk1 -o IdentitiesOnly=yes nikolay_fedorenko@adbe00
sudo mkdir -p /opt/bid-price-ui && sudo tar xzf /tmp/bid-price-ui.tgz -C /opt/bid-price-ui
sudo python3.12 -m venv /opt/bid-price-ui/venv
sudo /opt/bid-price-ui/venv/bin/pip install -r /opt/bid-price-ui/backend/requirements.txt
sudo cp /opt/bid-price-ui/deploy/config.env.example /opt/bid-price-ui/config.env
sudo cp /opt/bid-price-ui/deploy/bid-price-ui.service /etc/systemd/system/
# ExecStart должен указывать на venv uvicorn
sudo systemctl daemon-reload && sudo systemctl enable --now bid-price-ui
curl -sS http://127.0.0.1:3091/api/health
```

Туннель с ноутбука: `ssh -i ~/kk1 -o IdentitiesOnly=yes -L 3091:127.0.0.1:3091 nikolay_fedorenko@adbe00`

## Управление конфигом из UI

Вкладка **Управление**:

- kill-switch → `touch`/`rm` `/opt/foros/server/var/run/bid_price.disable` на FE
- редактор `bid_price.json`:
  - **Настройки по умолчанию** (`default_mode` / `default_percent`) — на все src без overrides
  - recommend knobs: `max_shade` / `min_wr_ratio` / `shade_step` / `max_uplift`
  - **расписание давления** (`schedule`): peak 00–09 MSK, catchup по `daily_fill_ratio`
  - таблица **исключений** (`sources`) + покрытие из ClickHouse (`/api/control/known_sources`)
- OpenAPI: `/docs` (Swagger UI), `/redoc`, `/openapi.json`, catalog `/api/control/knobs`
- область по умолчанию: **все FE** (canary — только явный выбор)
- после записи: **readback + digest** на каждом хосте, один retry при fail/mismatch
- UI показывает drift фермы vs локальное зеркало; кнопка «Выровнять overrides под default»
- локальное зеркало: `/opt/bid-price-ui/state/`

SSH на FE: ключ `FE_SSH_KEY` (копия `strategy_diag_adfe` в
`/opt/bid-price-ui/state/fe_ssh_key`, owner root, mode 600). Хосты без ключа в
ответе API помечаются `FAIL` — конфиг на них не меняется. Сейчас ключ
принимают как минимум `adfe100/101/103/104/200/201`.
