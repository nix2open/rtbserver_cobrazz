#!/usr/bin/env bash
# Per-src QPS admission ops control (no rebuild / no service restart required).
#
# Hot-reloaded by FCGIRtbServer:
#   /opt/foros/server/var/run/src_qps.disable  → global off
#   /opt/foros/server/etc/src_qps.json         → per-source max_qps / priority
#
# Usage:
#   src_qps_ctl.sh status
#   src_qps_ctl.sh off
#   src_qps_ctl.sh on
#   src_qps_ctl.sh show
#   src_qps_ctl.sh init-off
#
set -euo pipefail

DISABLE_FILE="${SRC_QPS_DISABLE_FILE:-/opt/foros/server/var/run/src_qps.disable}"
CONFIG_FILE="${SRC_QPS_CONFIG_FILE:-/opt/foros/server/etc/src_qps.json}"
EXAMPLE_FILE="${SRC_QPS_EXAMPLE:-/opt/foros/server/bin/src_qps.json.example}"

cmd="${1:-status}"

write_off_json_()
{
  mkdir -p "$(dirname "$CONFIG_FILE")"
  cat > "$CONFIG_FILE" <<'EOF'
{
  "enabled": false,
  "default_max_qps": 500,
  "default_priority": 0,
  "soft_pending_ratio": 0.7,
  "sources": {}
}
EOF
}

case "$cmd" in
  status)
    if [[ -e "$DISABLE_FILE" ]]; then
      echo "disable: ON ($DISABLE_FILE exists) → admission off"
    else
      echo "disable: OFF"
    fi
    if [[ -f "$CONFIG_FILE" ]]; then
      echo "config: $CONFIG_FILE"
      head -c 2000 "$CONFIG_FILE" || true
      echo
    else
      echo "config: missing ($CONFIG_FILE) → admission off"
      if [[ -f "$EXAMPLE_FILE" ]]; then
        echo "example: $EXAMPLE_FILE"
      fi
    fi
    ;;
  off)
    mkdir -p "$(dirname "$DISABLE_FILE")"
    touch "$DISABLE_FILE"
    echo "OK: touched $DISABLE_FILE (admission off, no restart)"
    ;;
  on)
    rm -f "$DISABLE_FILE"
    echo "OK: removed $DISABLE_FILE (limits still come from $CONFIG_FILE)"
    ;;
  show)
    if [[ -f "$CONFIG_FILE" ]]; then
      cat "$CONFIG_FILE"
    else
      echo "missing: $CONFIG_FILE" >&2
      exit 1
    fi
    ;;
  init-off)
    write_off_json_
    mkdir -p "$(dirname "$DISABLE_FILE")"
    touch "$DISABLE_FILE"
    echo "OK: wrote off JSON + disable file"
    ;;
  *)
    echo "usage: $0 status|off|on|show|init-off" >&2
    exit 2
    ;;
esac
