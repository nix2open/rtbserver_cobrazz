from functools import lru_cache

from pydantic import Field
from pydantic_settings import BaseSettings, SettingsConfigDict


_DEFAULT_FE_HOSTS = (
  "adfe100,adfe101,adfe103,adfe104,adfe105,adfe106,adfe107,adfe108,adfe109,adfe110,"
  "adfe200,adfe201,adfe202,adfe203,adfe205,adfe206,adfe207,adfe208,adfe209,adfe210,adfe211"
)


class Settings(BaseSettings):
  model_config = SettingsConfigDict(env_file="config.env", extra="ignore")

  app_name: str = "Bid price"
  bind_host: str = "0.0.0.0"
  bind_port: int = 3091

  clickhouse_host: str = "click00"
  clickhouse_port: int = 8123
  clickhouse_database: str = "default"
  clickhouse_user: str = "default"
  clickhouse_password: str = ""
  clickhouse_table: str = "bid_price_events"
  clickhouse_rimpression_table: str = "RImpression_recent"
  query_timeout_sec: int = 60
  default_tz: str = "Europe/Moscow"

  # Control plane (bid_price.json + kill-switch fan-out to FE)
  config_local_path: str = "/opt/bid-price-ui/state/bid_price.json"
  disable_local_path: str = "/opt/bid-price-ui/state/bid_price.disable"
  fe_canary: str = "adfe103"
  fe_hosts: str = Field(default=_DEFAULT_FE_HOSTS)
  fe_ssh_key: str = "/opt/bid-price-ui/state/fe_ssh_key"
  fe_ssh_timeout_sec: int = 8

  @property
  def fe_hosts_list(self) -> list[str]:
    hosts = [h.strip() for h in self.fe_hosts.split(",") if h.strip()]
    # keep canary first, unique
    ordered: list[str] = []
    for h in [self.fe_canary, *hosts]:
      if h not in ordered:
        ordered.append(h)
    return ordered


@lru_cache
def get_settings() -> Settings:
  return Settings()
