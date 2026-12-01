#!/usr/bin/env bash
# Bid-price ops control (no rebuild / no service restart required).
#
# Kill-switch and modes are hot-reloaded by FCGIRtbServer:
#   /opt/foros/server/var/run/bid_price.disable  → global off (ssv696+: skip evaluate)
#   /opt/foros/server/etc/bid_price.json         → per-source mode/percent
#
# Default in package example is default_mode=off and empty sources → no processing.
#
# Usage:
#   bid_price_ctl.sh status
#   bid_price_ctl.sh off          # touch disable file
#   bid_price_ctl.sh on           # remove disable file (JSON still decides modes)
#   bid_price_ctl.sh show
#   bid_price_ctl.sh init-off     # write safe off JSON + disable file
#
set -euo pipefail

DISABLE_FILE="${BID_PRICE_DISABLE_FILE:-/opt/foros/server/var/run/bid_price.disable}"
CONFIG_FILE="${BID_PRICE_CONFIG_FILE:-/opt/foros/server/etc/bid_price.json}"
OUT_RAM="${BID_PRICE_OUT:-/opt/foros/server/var/log/FCGIRtbServer/Out/BidPriceEvent.ram}"
EXAMPLE_FILE="${BID_PRICE_EXAMPLE:-/opt/foros/server/bin/bid_price.json.example}"

cmd="${1:-status}"

write_off_json_()
{
  mkdir -p "$(dirname "$CONFIG_FILE")"
  cat > "$CONFIG_FILE" <<'EOF'
{
  "default_mode": "off",
  "default_percent": 0,
  "max_uplift": 0.15,
  "max_shade": 0.30,
  "sources": {}
}
EOF
}

case "$cmd" in
  status)
    if [[ -e "$DISABLE_FILE" ]]; then
      echo "disable: ON ($DISABLE_FILE exists) → global off"
    else
      echo "disable: OFF"
    fi
    if [[ -f "$CONFIG_FILE" ]]; then
      echo "config: $CONFIG_FILE"
      head -c 2000 "$CONFIG_FILE" || true
      echo
    else
      echo "config: missing ($CONFIG_FILE) → code defaults to off"
      if [[ -f "$EXAMPLE_FILE" ]]; then
        echo "example: $EXAMPLE_FILE"
      fi
    fi
    if [[ -d "$OUT_RAM" ]]; then
      n=$(find "$OUT_RAM" -maxdepth 1 -type f -name 'BidPriceEvent_*' 2>/dev/null | wc -l | tr -d ' ')
      echo "out files: $n in $OUT_RAM"
    else
      echo "out: $OUT_RAM (missing)"
    fi
    ;;
  off)
    mkdir -p "$(dirname "$DISABLE_FILE")"
    touch "$DISABLE_FILE"
    echo "OK: touched $DISABLE_FILE (global off, no restart)"
    ;;
  on)
    rm -f "$DISABLE_FILE"
    echo "OK: removed $DISABLE_FILE (modes still come from $CONFIG_FILE)"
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
    echo "OK: wrote off JSON to $CONFIG_FILE and touched $DISABLE_FILE"
    ;;
  *)
    echo "Usage: $0 {status|off|on|show|init-off}" >&2
    exit 2
    ;;
esac
