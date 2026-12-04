from functools import lru_cache

from pydantic_settings import BaseSettings, SettingsConfigDict


class Settings(BaseSettings):
  model_config = SettingsConfigDict(env_file="config.env", extra="ignore")

  app_name: str = "Доступный инвентарь"
  bind_host: str = "127.0.0.1"
  bind_port: int = 3081
  session_secret: str = "change-me-in-production"
  session_ttl_hours: int = 720  # 30 days — persistent login
  cookie_name: str = "inv_plan_session"
  cookie_secure: bool = False

  # Auth: genius_desk_api (same as frontend login) or postgres (direct DB)
  auth_mode: str = "genius_desk_api"
  genius_desk_login_url: str = "https://platform.geniusdesk.ai/rest/login"
  pg_dsn: str = ""

  clickhouse_host: str = "click00"
  clickhouse_port: int = 8123
  clickhouse_database: str = "default"
  clickhouse_user: str = "default"
  clickhouse_password: str = ""
  clickhouse_view: str = "v_inventory_planning_daily"
  clickhouse_filter_dict: str = "inventory_planning_filter_dict"
  query_timeout_sec: int = 60
  max_result_rows: int = 1000
  default_tz: str = "Europe/Moscow"
  sample_rate_hint: float = 0.02


@lru_cache
def get_settings() -> Settings:
  return Settings()
