# Inventory Planning UI

Read-only UI + BFF for `default.v_inventory_planning_daily` (спека:
`docs/INVENTORY_PLANNING_UI_SPEC.md`).

## Auth

По умолчанию `AUTH_MODE=genius_desk_api`: проверка логина/пароля через
`https://platform.geniusdesk.ai/rest/login` — те же пользователи, что и в Genius Desk
frontend (продовая БД). Роли не проверяются.

Альтернатива: `AUTH_MODE=postgres` + `PG_DSN` (SHA-512+Base64 как `PasswordHelper`).

## Local

```bash
cd frontend && npm install && npm run build
cd ../backend
python3.12 -m venv ../.venv
../.venv/bin/pip install -r requirements.txt
cp ../deploy/config.env.example ../config.env
../.venv/bin/uvicorn app.main:app --app-dir . --reload --port 3081
```

## Deploy (adbe05)

См. `deploy/` — unit `inventory-planning-ui.service`, nginx на порту **3080**.

URL: `http://adbe05:3080/` или `http://192.168.3.33:3080/`
