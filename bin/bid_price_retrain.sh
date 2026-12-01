#!/usr/bin/env bash
# Daily BidPrice model retrain + fan-out to FE (hot reload, no cmgr restart).
# Cron example (adbe00 root):
#   15 4 * * * /opt/foros/server/bin/bid_price_retrain.sh >>/var/log/bid_price_retrain.log 2>&1
set -euo pipefail

RELEASE_DIR="${BID_PRICE_RETRAIN_DIR:-/opt/foros/server/var/bid_price}"
TRAIN_PY="${BID_PRICE_TRAIN_PY:-/opt/foros/server/bin/bid_price_train.py}"
MODEL_DST="${BID_PRICE_MODEL_DST:-/opt/foros/server/etc/bid_price_model.bin}"
CH_HOST="${BID_PRICE_CH_HOST:-localhost}"
DAYS="${BID_PRICE_TRAIN_DAYS:-14}"
MIN_AUC="${BID_PRICE_MIN_AUC:-0.55}"
FORCE_FLAG="${BID_PRICE_FORCE:-}"  # set to --force to always install
SSH_OPTS="-o BatchMode=yes -o StrictHostKeyChecking=no -o ConnectTimeout=10"

FES=(
  adfe100 adfe101 adfe103 adfe104 adfe105 adfe106 adfe107 adfe108 adfe109 adfe110
  adfe200 adfe201 adfe202 adfe203 adfe205 adfe206 adfe207 adfe208 adfe209 adfe210 adfe211
)

mkdir -p "$RELEASE_DIR"
STAMP=$(date -u +%Y%m%dT%H%M%SZ)
OUT="$RELEASE_DIR/bid_price_model.$STAMP.bin"
METRICS="$RELEASE_DIR/metrics.$STAMP.json"
LATEST="$RELEASE_DIR/bid_price_model.latest.bin"

echo "==== bid_price_retrain $STAMP ===="

# Prefer local clickhouse when running on click00; else ssh hop from hub.
if command -v clickhouse-client >/dev/null 2>&1; then
  CH_HOST=localhost
fi

# Influx 192.168.10.144 is often unreachable from hub/CH — metrics go to ClickHouse.
python3 "$TRAIN_PY" \
  --clickhouse-host "$CH_HOST" \
  --days "$DAYS" \
  --min-auc "$MIN_AUC" \
  --out "$OUT" \
  --metrics-json "$METRICS" \
  --model-version "$STAMP" \
  --skip-influx \
  $FORCE_FLAG

if [[ ! -f "$OUT" ]]; then
  echo "No model file written (gate failed). Abort fan-out."
  exit 4
fi

cp -f "$OUT" "$LATEST"
cp -f "$OUT" "$MODEL_DST"

# Fan-out from this host if we have root ssh to FE (typically adbe00 with agent).
ok=0
bad=0
for h in "${FES[@]}"; do
  if scp $SSH_OPTS "$OUT" "root@$h:$MODEL_DST" >/dev/null 2>&1; then
    ok=$((ok + 1))
  else
    echo "WARN scp fail $h"
    bad=$((bad + 1))
  fi
done
echo "fanout ok=$ok bad=$bad dst=$MODEL_DST"
echo "==== done $STAMP ===="
