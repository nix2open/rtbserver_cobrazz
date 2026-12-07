from __future__ import annotations

import hashlib
import json
import os
import shlex
import subprocess
import tempfile
import uuid
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Literal

from .config import Settings

ALLOWED_MODES = ("off", "shadow", "margin", "optimal")
Scope = Literal["canary", "all"]

REMOTE_CONFIG = "/opt/foros/server/etc/bid_price.json"
REMOTE_DISABLE = "/opt/foros/server/var/run/bid_price.disable"


@dataclass
class HostResult:
  host: str
  ok: bool
  disabled: bool | None = None
  config: dict[str, Any] | None = None
  error: str | None = None
  matched: bool | None = None


def default_config() -> dict[str, Any]:
  from .schemas import (
    DEFAULT_MAX_SHADE,
    DEFAULT_MAX_UPLIFT,
    DEFAULT_MIN_WR_RATIO,
    DEFAULT_SHADE_STEP,
  )

  return {
    "default_mode": "off",
    "default_percent": 0,
    "max_uplift": DEFAULT_MAX_UPLIFT,
    "max_shade": DEFAULT_MAX_SHADE,
    "min_wr_ratio": DEFAULT_MIN_WR_RATIO,
    "shade_step": DEFAULT_SHADE_STEP,
    "sources": {},
  }


def config_digest(config: dict[str, Any] | None) -> str | None:
  """Stable digest of normalized config JSON (order-independent)."""
  if config is None:
    return None
  canonical = json.dumps(
    config, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
  return hashlib.sha256(canonical.encode("utf-8")).hexdigest()


def configs_match(
  left: dict[str, Any] | None, right: dict[str, Any] | None) -> bool:
  if left is None or right is None:
    return left is right
  return config_digest(left) == config_digest(right)


def validate_config(raw: Any) -> dict[str, Any]:
  """Validate and normalize bid_price.json. Raises ValueError on bad input."""
  from .schemas import BidPriceConfigModel

  if not isinstance(raw, dict):
    raise ValueError("config must be a JSON object")

  # Soft-normalize before pydantic (modes lowercased; source ids stripped).
  sources_in = raw.get("sources", {})
  if not isinstance(sources_in, dict):
    raise ValueError("sources must be an object")
  normalized_sources: dict[str, Any] = {}
  for source_id, block in sources_in.items():
    sid = str(source_id).strip()
    if not sid or len(sid) > 64 or any(c in sid for c in ' \t\n\r"{}'):
      raise ValueError(f"invalid source_id: {source_id!r}")
    if not isinstance(block, dict):
      raise ValueError(f"sources[{sid}] must be an object")
    normalized_sources[sid] = {
      "mode": str(block.get("mode", "off")).strip().lower(),
      "percent": block.get(
        "percent", raw.get("default_percent", 0)),
    }

  payload: dict[str, Any] = {
    "default_mode": str(raw.get("default_mode", "off")).strip().lower(),
    "default_percent": raw.get("default_percent", 0),
    "max_uplift": raw.get("max_uplift", 0.15),
    "max_shade": raw.get("max_shade", 0.30),
    "min_wr_ratio": raw.get("min_wr_ratio", 0.85),
    "shade_step": raw.get("shade_step", 0.05),
    "sources": normalized_sources,
  }
  if "schedule" in raw and raw["schedule"] is not None:
    payload["schedule"] = raw["schedule"]
  try:
    model = BidPriceConfigModel.model_validate(payload)
  except Exception as exc:
    raise ValueError(str(exc)) from exc
  dumped = model.model_dump(mode="python")
  # Omit null schedule so FE JSON stays compact when unused.
  if dumped.get("schedule") is None:
    dumped.pop("schedule", None)
  return dumped


def _ssh_base(settings: Settings) -> list[str]:
  cmd = [
    "ssh",
    "-o", "BatchMode=yes",
    "-o", "StrictHostKeyChecking=no",
    "-o", f"ConnectTimeout={settings.fe_ssh_timeout_sec}",
  ]
  if settings.fe_ssh_key:
    cmd.extend(["-i", settings.fe_ssh_key, "-o", "IdentitiesOnly=yes"])
  return cmd


def _scp_base(settings: Settings) -> list[str]:
  cmd = [
    "scp",
    "-o", "BatchMode=yes",
    "-o", "StrictHostKeyChecking=no",
    "-o", f"ConnectTimeout={settings.fe_ssh_timeout_sec}",
  ]
  if settings.fe_ssh_key:
    cmd.extend(["-i", settings.fe_ssh_key, "-o", "IdentitiesOnly=yes"])
  return cmd


def _run(cmd: list[str], timeout: int) -> subprocess.CompletedProcess[str]:
  return subprocess.run(
    cmd,
    check=False,
    capture_output=True,
    text=True,
    timeout=timeout,
  )


def hosts_for_scope(settings: Settings, scope: Scope) -> list[str]:
  if scope == "canary":
    return [settings.fe_canary]
  return list(settings.fe_hosts_list)


def ensure_local_state(settings: Settings) -> None:
  Path(settings.config_local_path).parent.mkdir(parents=True, exist_ok=True)
  Path(settings.disable_local_path).parent.mkdir(parents=True, exist_ok=True)


def read_local_config(settings: Settings) -> dict[str, Any]:
  ensure_local_state(settings)
  path = Path(settings.config_local_path)
  if not path.exists():
    return default_config()
  try:
    return validate_config(json.loads(path.read_text(encoding="utf-8")))
  except Exception:
    return default_config()


def write_local_config(settings: Settings, config: dict[str, Any]) -> None:
  ensure_local_state(settings)
  path = Path(settings.config_local_path)
  tmp = path.with_suffix(".tmp")
  tmp.write_text(json.dumps(config, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
  os.replace(tmp, path)


def read_local_disabled(settings: Settings) -> bool:
  return Path(settings.disable_local_path).exists()


def write_local_disabled(settings: Settings, disabled: bool) -> None:
  ensure_local_state(settings)
  path = Path(settings.disable_local_path)
  if disabled:
    path.write_text("1\n", encoding="utf-8")
  elif path.exists():
    path.unlink()


def probe_host(settings: Settings, host: str) -> HostResult:
  # Single remote script; markers isolate payload from motd/sshrc noise.
  remote = (
    "set +e; "
    f"if [ -e {shlex.quote(REMOTE_DISABLE)} ]; then D=1; else D=0; fi; "
    f"if [ -f {shlex.quote(REMOTE_CONFIG)} ]; then "
    f"C=$(cat {shlex.quote(REMOTE_CONFIG)}); else C=null; fi; "
    "printf '%s\\n' \"BPSTAT d=$D\"; "
    "printf '%s\\n' 'BPCFG_BEGIN'; "
    "printf '%s\\n' \"$C\"; "
    "printf '%s\\n' 'BPCFG_END'"
  )
  # ssh joins argv with spaces — keep remote script as a single argument.
  cmd = _ssh_base(settings) + [f"root@{host}", f"bash -c {shlex.quote(remote)}"]
  try:
    proc = _run(cmd, timeout=settings.fe_ssh_timeout_sec + 5)
  except subprocess.TimeoutExpired:
    return HostResult(host=host, ok=False, error="ssh timeout")
  except Exception as exc:
    return HostResult(host=host, ok=False, error=str(exc))
  if proc.returncode != 0:
    err = (proc.stderr or proc.stdout or f"exit {proc.returncode}").strip()
    return HostResult(host=host, ok=False, error=err[:400])
  try:
    out = proc.stdout or ""
    disabled = None
    for line in out.splitlines():
      if line.startswith("BPSTAT "):
        disabled = "d=1" in line.split(" ", 1)[1]
        break
    begin = out.find("BPCFG_BEGIN")
    end = out.find("BPCFG_END")
    if begin < 0 or end < 0 or disabled is None:
      raise ValueError(f"markers missing: {out[:200]!r}")
    raw = out[begin + len("BPCFG_BEGIN"):end].strip()
    cfg = None
    if raw and raw != "null":
      cfg = validate_config(json.loads(raw))
    return HostResult(host=host, ok=True, disabled=disabled, config=cfg)
  except Exception as exc:
    return HostResult(host=host, ok=False, error=f"bad probe payload: {exc}")


def push_config_host(settings: Settings, host: str, config: dict[str, Any]) -> HostResult:
  text = json.dumps(config, ensure_ascii=False, indent=2) + "\n"
  with tempfile.NamedTemporaryFile("w", encoding="utf-8", suffix=".json", delete=False) as fh:
    fh.write(text)
    local_tmp = fh.name
  # Unique per call — parallel fan-out shares one PID.
  remote_tmp = f"/tmp/bid_price.json.{os.getpid()}.{uuid.uuid4().hex}"
  try:
    scp = _scp_base(settings) + [local_tmp, f"root@{host}:{remote_tmp}"]
    proc = _run(scp, timeout=settings.fe_ssh_timeout_sec + 10)
    if proc.returncode != 0:
      err = (proc.stderr or proc.stdout or f"scp exit {proc.returncode}").strip()
      return HostResult(host=host, ok=False, error=err[:400], matched=False)
    install = (
      f"mkdir -p /opt/foros/server/etc && "
      f"mv -f {shlex.quote(remote_tmp)} {shlex.quote(REMOTE_CONFIG)} && "
      f"chmod 644 {shlex.quote(REMOTE_CONFIG)}"
    )
    proc2 = _run(
      _ssh_base(settings) + [f"root@{host}", f"bash -c {shlex.quote(install)}"],
      timeout=settings.fe_ssh_timeout_sec + 5,
    )
    if proc2.returncode != 0:
      err = (proc2.stderr or proc2.stdout or f"install exit {proc2.returncode}").strip()
      return HostResult(host=host, ok=False, error=err[:400], matched=False)
    # Read back and refuse silent drift (partial/stale write).
    probe = probe_host(settings, host)
    if not probe.ok:
      return HostResult(
        host=host,
        ok=False,
        matched=False,
        error=f"push ok, probe failed: {probe.error}",
      )
    if not configs_match(probe.config, config):
      return HostResult(
        host=host,
        ok=False,
        disabled=probe.disabled,
        config=probe.config,
        matched=False,
        error="push ok, remote config mismatch after readback",
      )
    return HostResult(
      host=host,
      ok=True,
      disabled=probe.disabled,
      config=probe.config,
      matched=True,
    )
  except subprocess.TimeoutExpired:
    return HostResult(host=host, ok=False, error="ssh/scp timeout", matched=False)
  except Exception as exc:
    return HostResult(host=host, ok=False, error=str(exc), matched=False)
  finally:
    try:
      os.unlink(local_tmp)
    except OSError:
      pass


def set_disable_host(settings: Settings, host: str, disabled: bool) -> HostResult:
  if disabled:
    remote = (
      f"mkdir -p /opt/foros/server/var/run && "
      f"touch {shlex.quote(REMOTE_DISABLE)}"
    )
  else:
    remote = f"rm -f {shlex.quote(REMOTE_DISABLE)}"
  try:
    proc = _run(
      _ssh_base(settings) + [f"root@{host}", f"bash -c {shlex.quote(remote)}"],
      timeout=settings.fe_ssh_timeout_sec + 5,
    )
  except subprocess.TimeoutExpired:
    return HostResult(host=host, ok=False, error="ssh timeout")
  except Exception as exc:
    return HostResult(host=host, ok=False, error=str(exc))
  if proc.returncode != 0:
    err = (proc.stderr or proc.stdout or f"exit {proc.returncode}").strip()
    return HostResult(host=host, ok=False, error=err[:400])
  return HostResult(host=host, ok=True, disabled=disabled)


def _fanout(
  settings: Settings,
  hosts: list[str],
  worker,
) -> list[HostResult]:
  results: list[HostResult] = []
  if not hosts:
    return results
  with ThreadPoolExecutor(max_workers=min(12, len(hosts))) as pool:
    futs = {pool.submit(worker, host): host for host in hosts}
    for fut in as_completed(futs):
      try:
        results.append(fut.result())
      except Exception as exc:
        results.append(HostResult(host=futs[fut], ok=False, error=str(exc)))
  results.sort(key=lambda r: r.host)
  return results


def _merge_host_results(
  primary: list[HostResult], retry: list[HostResult]) -> list[HostResult]:
  by_host = {r.host: r for r in primary}
  for r in retry:
    by_host[r.host] = r
  return sorted(by_host.values(), key=lambda r: r.host)


def _fanout_summary(results: list[HostResult]) -> dict[str, Any]:
  ok = sum(1 for r in results if r.ok)
  matched = sum(1 for r in results if r.matched)
  mismatched = sum(1 for r in results if r.matched is False)
  return {
    "total": len(results),
    "ok": ok,
    "failed": len(results) - ok,
    "verified": matched,
    "mismatched": mismatched,
  }


def status(settings: Settings, scope: Scope = "all") -> dict[str, Any]:
  hosts = hosts_for_scope(settings, scope)
  probed = _fanout(settings, hosts, lambda h: probe_host(settings, h))
  local_cfg = read_local_config(settings)
  local_disabled = read_local_disabled(settings)
  local_digest = config_digest(local_cfg)
  ok_hosts = [r for r in probed if r.ok]
  disabled_true = sum(1 for r in ok_hosts if r.disabled)
  disabled_false = sum(1 for r in ok_hosts if r.disabled is False)
  matched = 0
  drifted = 0
  host_rows: list[dict[str, Any]] = []
  for r in probed:
    is_matched = configs_match(r.config, local_cfg) if r.ok else None
    if is_matched is True:
      matched += 1
    elif is_matched is False:
      drifted += 1
    host_rows.append({
      "host": r.host,
      "ok": r.ok,
      "disabled": r.disabled,
      "config": r.config,
      "error": r.error,
      "matched": is_matched,
      "digest": config_digest(r.config) if r.ok else None,
    })
  return {
    "local": {
      "config": local_cfg,
      "disabled": local_disabled,
      "config_path": settings.config_local_path,
      "disable_path": settings.disable_local_path,
      "digest": local_digest,
    },
    "canary": settings.fe_canary,
    "scope": scope,
    "hosts": host_rows,
    "summary": {
      "total": len(probed),
      "ok": len(ok_hosts),
      "failed": len(probed) - len(ok_hosts),
      "disabled": disabled_true,
      "enabled": disabled_false,
      "matched": matched,
      "drifted": drifted,
    },
  }


def apply_config(
  settings: Settings,
  config: dict[str, Any],
  scope: Scope,
) -> dict[str, Any]:
  cfg = validate_config(config)
  write_local_config(settings, cfg)
  hosts = hosts_for_scope(settings, scope)
  results = _fanout(settings, hosts, lambda h: push_config_host(settings, h, cfg))
  failed_hosts = [r.host for r in results if not r.ok]
  if failed_hosts:
    retry = _fanout(
      settings, failed_hosts, lambda h: push_config_host(settings, h, cfg))
    results = _merge_host_results(results, retry)
  summary = _fanout_summary(results)
  return {
    "config": cfg,
    "scope": scope,
    "digest": config_digest(cfg),
    "hosts": [
      {
        "host": r.host,
        "ok": r.ok,
        "error": r.error,
        "matched": r.matched,
      }
      for r in results
    ],
    "summary": summary,
  }


def apply_disable(
  settings: Settings,
  disabled: bool,
  scope: Scope,
) -> dict[str, Any]:
  write_local_disabled(settings, disabled)
  hosts = hosts_for_scope(settings, scope)
  results = _fanout(settings, hosts, lambda h: set_disable_host(settings, h, disabled))
  failed_hosts = [r.host for r in results if not r.ok]
  if failed_hosts:
    retry = _fanout(
      settings,
      failed_hosts,
      lambda h: set_disable_host(settings, h, disabled),
    )
    results = _merge_host_results(results, retry)
  return {
    "disabled": disabled,
    "scope": scope,
    "hosts": [
      {"host": r.host, "ok": r.ok, "error": r.error} for r in results
    ],
    "summary": {
      "total": len(results),
      "ok": sum(1 for r in results if r.ok),
      "failed": sum(1 for r in results if not r.ok),
    },
  }


def seed_local_from_canary(settings: Settings) -> dict[str, Any] | None:
  """If local config is missing, copy from canary."""
  path = Path(settings.config_local_path)
  if path.exists():
    return None
  probe = probe_host(settings, settings.fe_canary)
  if not probe.ok or not probe.config:
    return None
  write_local_config(settings, probe.config)
  write_local_disabled(settings, bool(probe.disabled))
  return probe.config
