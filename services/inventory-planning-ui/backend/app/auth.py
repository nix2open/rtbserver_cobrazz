"""Auth compatible with Genius Desk frontend login (prod users)."""

from __future__ import annotations

import base64
import hashlib
import json
import time
from dataclasses import dataclass
from typing import Optional

import httpx
from itsdangerous import BadSignature, SignatureExpired, URLSafeTimedSerializer

from .config import Settings


@dataclass
class AuthUser:
  email: str
  user_id: Optional[int] = None
  account_id: Optional[int] = None
  display_name: Optional[str] = None


def _serializer(settings: Settings) -> URLSafeTimedSerializer:
  return URLSafeTimedSerializer(settings.session_secret, salt="inv-plan-auth")


def encrypt_password(password: str) -> str:
  """Same as Genius Desk PasswordHelper: SHA-512 → Base64."""
  digest = hashlib.sha512(password.encode("utf-8")).digest()
  return base64.b64encode(digest).decode("utf-8")


def create_session_token(settings: Settings, user: AuthUser) -> str:
  payload = {
    "email": user.email,
    "user_id": user.user_id,
    "account_id": user.account_id,
    "display_name": user.display_name,
    "iat": int(time.time()),
  }
  return _serializer(settings).dumps(payload)


def parse_session_token(settings: Settings, token: str) -> Optional[AuthUser]:
  try:
    data = _serializer(settings).loads(
      token, max_age=settings.session_ttl_hours * 3600
    )
  except (BadSignature, SignatureExpired):
    return None
  if not isinstance(data, dict) or not data.get("email"):
    return None
  return AuthUser(
    email=str(data["email"]),
    user_id=data.get("user_id"),
    account_id=data.get("account_id"),
    display_name=data.get("display_name"),
  )


async def authenticate(settings: Settings, login: str, password: str) -> AuthUser:
  login = (login or "").strip()
  if not login or not password:
    raise AuthError("Укажите e-mail и пароль")

  mode = (settings.auth_mode or "genius_desk_api").lower().strip()
  if mode == "postgres":
    return await _authenticate_postgres(settings, login, password)
  return await _authenticate_genius_desk(settings, login, password)


class AuthError(Exception):
  pass


async def _authenticate_genius_desk(
  settings: Settings, login: str, password: str
) -> AuthUser:
  """Call the same /rest/login as the Genius Desk SPA — checks prod DB."""
  try:
    async with httpx.AsyncClient(timeout=20.0, verify=True) as client:
      resp = await client.post(
        settings.genius_desk_login_url,
        json={"login": login, "password": password},
        headers={"Content-Type": "application/json", "Accept": "application/json"},
      )
  except httpx.HTTPError as exc:
    raise AuthError(f"Сервис авторизации недоступен: {exc}") from exc

  if resp.status_code in (401, 403):
    raise AuthError("Неправильный e-mail или пароль")
  if resp.status_code >= 400:
    raise AuthError("Ошибка авторизации")

  data = {}
  try:
    data = resp.json()
  except json.JSONDecodeError:
    data = {}

  return AuthUser(
    email=login,
    user_id=_as_int(data.get("id")),
    account_id=_as_int(data.get("accountId") or data.get("account_id")),
    display_name=login,
  )


async def _authenticate_postgres(
  settings: Settings, login: str, password: str
) -> AuthUser:
  if not settings.pg_dsn:
    raise AuthError("PG_DSN не настроен")

  import psycopg

  encrypted = encrypt_password(password)
  sql = """
    SELECT u.user_id, u.account_id, u.first_name, u.last_name, u.status,
           u.auth_type, uc.email, uc.password, uc.blocked_until
    FROM users u
    JOIN usercredentials uc ON u.user_credential_id = uc.user_credential_id
    WHERE lower(uc.email) = lower(%s)
    LIMIT 2
  """
  try:
    with psycopg.connect(settings.pg_dsn, connect_timeout=10) as conn:
      with conn.cursor() as cur:
        cur.execute(sql, (login,))
        rows = cur.fetchall()
  except Exception as exc:
    raise AuthError(f"Ошибка БД авторизации: {exc}") from exc

  if not rows:
    raise AuthError("Неправильный e-mail или пароль")
  if len(rows) > 1:
    raise AuthError("Найдено несколько учёток с таким e-mail")

  (
    user_id,
    account_id,
    first_name,
    last_name,
    status,
    auth_type,
    email,
    stored_password,
    blocked_until,
  ) = rows[0]

  if status == "D":
    raise AuthError("Учётная запись удалена")
  if status == "I":
    raise AuthError("Учётная запись неактивна")
  if blocked_until is not None:
    from datetime import datetime

    now = datetime.now(blocked_until.tzinfo) if getattr(blocked_until, "tzinfo", None) else datetime.now()
    if blocked_until > now:
      raise AuthError("Учётная запись временно заблокирована")

  if (auth_type or "PSWD") != "PSWD":
    raise AuthError("Для LDAP-пользователей используйте вход через Genius Desk API")

  if not stored_password or stored_password != encrypted:
    raise AuthError("Неправильный e-mail или пароль")

  display = f"{first_name or ''} {last_name or ''}".strip() or email
  return AuthUser(
    email=email,
    user_id=int(user_id),
    account_id=int(account_id) if account_id is not None else None,
    display_name=display,
  )


def _as_int(value) -> Optional[int]:
  try:
    return int(value) if value is not None else None
  except (TypeError, ValueError):
    return None
