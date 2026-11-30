#!/bin/bash
# Clean orphan BidCostStat native logs and related junk on the predictor host.
# BidCost_*.csv for ClickHouse lives in ResearchLogs/BidCost and is not touched
# except optional Error/BidCost_* purge.
#
# Usage (adbe00, root or sudo):
#   bidcost_stat_cleaner.sh once
#   bidcost_stat_cleaner.sh install-cron
#   bidcost_stat_cleaner.sh status
#   bidcost_stat_cleaner.sh seed-sample

set -euo pipefail

LOG_ROOT="${BIDCOST_CLEAN_LOG_ROOT:-/opt/foros/server/var/log/Predictor/ResearchLogs}"
PRED_ROOT="${BIDCOST_CLEAN_PRED_ROOT:-/opt/foros/server/var/log/Predictor}"
ERROR_ROOT="${BIDCOST_CLEAN_ERROR_ROOT:-/opt/foros/server/var/log/ClickhouseUploader/Error}"
SAMPLE_DIR="${BIDCOST_CLEAN_SAMPLE_DIR:-$LOG_ROOT/_sample_BidCost}"
STATE_DIR="${BIDCOST_CLEAN_STATE_DIR:-/opt/foros/server/var/run}"
LOG_FILE="${BIDCOST_CLEAN_LOG:-/opt/foros/server/var/log/bidcost_stat_cleaner.log}"
CRON_FILE="${BIDCOST_CLEAN_CRON_FILE:-/etc/cron.d/bidcost-stat-cleaner}"

# Live native BidCostStat.* retention (merger is unused).
NATIVE_KEEP_FILES="${BIDCOST_CLEAN_NATIVE_KEEP:-5}"
NATIVE_MAX_AGE_MIN="${BIDCOST_CLEAN_NATIVE_MAX_AGE_MIN:-60}"

# Quarantine / junk dirs: _quarantine_BidCostStat*, _q_BidCostStat*, *.junk*
# Default 0: drop immediately (native pipeline is unused).
QUARANTINE_MAX_AGE_DAY="${BIDCOST_CLEAN_QUARANTINE_MAX_AGE_DAY:-0}"

# Failed CH uploads for BidCost CSV only.
ERROR_BIDCOST_MAX_AGE_DAY="${BIDCOST_CLEAN_ERROR_BIDCOST_MAX_AGE_DAY:-1}"

# Stale published models (not loaded by CM when older than expire_timeout).
CONFIG_KEEP_DIRS="${BIDCOST_CLEAN_CONFIG_KEEP:-1}"

MERGER_TRACE_MAX_MB="${BIDCOST_CLEAN_MERGER_TRACE_MAX_MB:-100}"

ts() { date -u +'%Y-%m-%dT%H:%M:%SZ'; }

log() {
  local line
  line="$(ts) $*"
  echo "$line"
  mkdir -p "$(dirname "$LOG_FILE")" 2>/dev/null || true
  echo "$line" >>"$LOG_FILE" 2>/dev/null || true
}

usage() {
  sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
  exit "${1:-0}"
}

ensure_sample_dir() {
  mkdir -p "$SAMPLE_DIR"
}

seed_sample() {
  ensure_sample_dir
  local n_native n_csv n_cfg
  n_native=$(find "$SAMPLE_DIR" -maxdepth 1 -type f -name 'BidCostStat.*' 2>/dev/null | wc -l | tr -d ' ')
  n_csv=$(find "$SAMPLE_DIR" -maxdepth 1 -type f -name 'BidCost_*.csv' 2>/dev/null | wc -l | tr -d ' ')
  n_cfg=$(find "$SAMPLE_DIR" -maxdepth 1 -type f -name 'bid_cost.csv.sample' 2>/dev/null | wc -l | tr -d ' ')

  if [[ "$n_native" -eq 0 ]]; then
    local src
    src=$(ls -1t "$LOG_ROOT/BidCostStat"/BidCostStat.* 2>/dev/null | head -1 || true)
    if [[ -n "$src" ]]; then
      cp -a "$src" "$SAMPLE_DIR/"
      log "sample: kept native $(basename "$src")"
    fi
  fi

  if [[ "$n_csv" -eq 0 ]]; then
    local src
    src=$(ls -1t "$LOG_ROOT/BidCost"/BidCost_*.csv 2>/dev/null | head -1 || true)
    if [[ -n "$src" ]]; then
      # Prefer a small file; fall back to head of a large one.
      local sz
      sz=$(stat -c%s "$src" 2>/dev/null || echo 0)
      if [[ "$sz" -gt 1048576 ]]; then
        head -c 65536 "$src" >"$SAMPLE_DIR/$(basename "$src").sample"
        log "sample: kept csv head $(basename "$src").sample"
      else
        cp -a "$src" "$SAMPLE_DIR/"
        log "sample: kept csv $(basename "$src")"
      fi
    fi
  fi

  if [[ "$n_cfg" -eq 0 ]]; then
    local newest cfg
    newest=$(ls -1 "$PRED_ROOT/BidCostConfig" 2>/dev/null | sort | tail -1 || true)
    cfg="$PRED_ROOT/BidCostConfig/$newest/bid_cost.csv"
    if [[ -f "$cfg" ]]; then
      head -c 65536 "$cfg" >"$SAMPLE_DIR/bid_cost.csv.sample"
      echo "# source=$cfg" >>"$SAMPLE_DIR/bid_cost.csv.sample"
      log "sample: kept bid_cost.csv.sample from $newest"
    fi
  fi

  # Tiny README for ops.
  if [[ ! -f "$SAMPLE_DIR/README.txt" ]]; then
    cat >"$SAMPLE_DIR/README.txt" <<'EOF'
Sample artefacts for the deprecated BidCostStat / BidCostConfig pipeline.

- BidCostStat.*  : native TSV (RIM → SyncLogs → ResearchLogs/BidCostStat)
- BidCost_*.csv  : CSV twin used by ClickHouse (ResearchLogs/BidCost)
- bid_cost.csv.sample : published model fragment (last gen ~2022-04)

Live bidding no longer loads BidCostConfig (CM expire_timeout=30d).
Native BidCostStat.* has no consumer while BidCostPredictorMerger is down.
EOF
  fi
}

clean_live_native() {
  local dir="$LOG_ROOT/BidCostStat"
  [[ -d "$dir" ]] || return 0

  # Age-based purge.
  local removed
  removed=$(find "$dir" -maxdepth 1 -type f -name 'BidCostStat.*' \
    -mmin "+${NATIVE_MAX_AGE_MIN}" -print 2>/dev/null | wc -l | tr -d ' ')
  if [[ "$removed" -gt 0 ]]; then
    find "$dir" -maxdepth 1 -type f -name 'BidCostStat.*' \
      -mmin "+${NATIVE_MAX_AGE_MIN}" -delete 2>/dev/null || true
    log "live native: deleted $removed files older than ${NATIVE_MAX_AGE_MIN}m"
  fi

  # Keep only the newest N files even if young (cap growth).
  local files
  mapfile -t files < <(ls -1t "$dir"/BidCostStat.* 2>/dev/null || true)
  if ((${#files[@]} > NATIVE_KEEP_FILES)); then
    local drop=("${files[@]:NATIVE_KEEP_FILES}")
    rm -f -- "${drop[@]}"
    log "live native: trimmed $((${#files[@]} - NATIVE_KEEP_FILES)) excess (keep $NATIVE_KEEP_FILES)"
  fi
}

dir_older_than_days() {
  # Age 0 => treat as always eligible (ops force-clean).
  local path="$1" days="$2"
  if [[ "$days" -le 0 ]]; then
    return 0
  fi
  find "$path" -maxdepth 0 -mtime "+${days}" | grep -q .
}

clean_quarantine_dirs() {
  local d name
  shopt -s nullglob
  for d in "$LOG_ROOT"/_quarantine_BidCostStat* \
           "$LOG_ROOT"/_q_BidCostStat* \
           "$LOG_ROOT"/BidCostStat.junk*; do
    [[ -e "$d" ]] || continue
    name=$(basename "$d")
    # Always drop explicit junk_* ; quarantine after age (0 = all).
    if [[ "$name" == BidCostStat.junk* ]] || \
       dir_older_than_days "$d" "$QUARANTINE_MAX_AGE_DAY"; then
      local sz
      sz=$(du -sh "$d" 2>/dev/null | awk '{print $1}')
      rm -rf -- "$d"
      log "removed quarantine/junk $name ($sz)"
    fi
  done
  shopt -u nullglob
}

clean_error_bidcost() {
  [[ -d "$ERROR_ROOT" ]] || return 0
  local n
  if [[ "$ERROR_BIDCOST_MAX_AGE_DAY" -le 0 ]]; then
    n=$(find "$ERROR_ROOT" -maxdepth 1 -type f -name 'BidCost_*' -print 2>/dev/null | wc -l | tr -d ' ')
    if [[ "$n" -gt 0 ]]; then
      find "$ERROR_ROOT" -maxdepth 1 -type f -name 'BidCost_*' -delete 2>/dev/null || true
      log "Error: deleted $n BidCost_* (age=0, all)"
    fi
    return 0
  fi
  n=$(find "$ERROR_ROOT" -maxdepth 1 -type f -name 'BidCost_*' \
    -mtime "+${ERROR_BIDCOST_MAX_AGE_DAY}" -print 2>/dev/null | wc -l | tr -d ' ')
  if [[ "$n" -gt 0 ]]; then
    find "$ERROR_ROOT" -maxdepth 1 -type f -name 'BidCost_*' \
      -mtime "+${ERROR_BIDCOST_MAX_AGE_DAY}" -delete 2>/dev/null || true
    log "Error: deleted $n BidCost_* older than ${ERROR_BIDCOST_MAX_AGE_DAY}d"
  fi
}

clean_bidcost_config() {
  local root="$PRED_ROOT/BidCostConfig"
  [[ -d "$root" ]] || return 0
  mapfile -t dirs < <(ls -1 "$root" 2>/dev/null | sort || true)
  if ((${#dirs[@]} <= CONFIG_KEEP_DIRS)); then
    return 0
  fi
  local keep=("${dirs[@]: -CONFIG_KEEP_DIRS}")
  local d
  for d in "${dirs[@]}"; do
    local keep_it=0
    local k
    for k in "${keep[@]}"; do
      [[ "$d" == "$k" ]] && keep_it=1 && break
    done
    if [[ "$keep_it" -eq 0 ]]; then
      rm -rf -- "$root/$d"
      log "BidCostConfig: removed $d"
    fi
  done
}

clean_merger_trace() {
  local trace="$PRED_ROOT/BidCostPredictorMerger/BidCostPredictorMerger.trace"
  [[ -f "$trace" ]] || return 0
  local mb
  mb=$(( $(stat -c%s "$trace") / 1024 / 1024 ))
  if (( mb > MERGER_TRACE_MAX_MB )); then
    : >"$trace"
    log "merger trace: truncated (${mb}M > ${MERGER_TRACE_MAX_MB}M)"
  fi
}

cmd_status() {
  echo "sample_dir: $SAMPLE_DIR"
  if [[ -d "$SAMPLE_DIR" ]]; then
    ls -la "$SAMPLE_DIR" | sed -n '1,20p'
  else
    echo "(missing)"
  fi
  echo
  echo "live BidCostStat: $(ls "$LOG_ROOT/BidCostStat" 2>/dev/null | wc -l) files"
  echo "live BidCost CSV: $(ls "$LOG_ROOT/BidCost" 2>/dev/null | wc -l) files"
  echo "BidCostConfig dirs: $(ls "$PRED_ROOT/BidCostConfig" 2>/dev/null | wc -l)"
  du -sh "$LOG_ROOT/BidCostStat" "$LOG_ROOT/BidCost" \
    "$PRED_ROOT/BidCostConfig" \
    "$PRED_ROOT/BidCostPredictorMerger" \
    "$LOG_ROOT"/BidCostStat.junk* \
    "$LOG_ROOT"/_quarantine_BidCostStat* \
    2>/dev/null | sort -h || true
  echo
  echo "cron: $CRON_FILE"
  [[ -f "$CRON_FILE" ]] && cat "$CRON_FILE" || echo "(not installed)"
}

cmd_once() {
  seed_sample
  clean_live_native
  clean_quarantine_dirs
  clean_error_bidcost
  clean_bidcost_config
  clean_merger_trace
  log "once: done"
}

cmd_install_cron() {
  local bin
  bin="$(cd "$(dirname "$0")" && pwd)/$(basename "$0")"
  if [[ ! -x "$bin" ]]; then
    chmod +x "$bin" || true
  fi
  # Prefer installed path when present.
  if [[ -x /opt/foros/server/bin/bidcost_stat_cleaner.sh ]]; then
    bin=/opt/foros/server/bin/bidcost_stat_cleaner.sh
  fi
  cat >"$CRON_FILE" <<EOF
# Purge orphan BidCostStat native backlog / junk (merger unused).
SHELL=/bin/bash
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/opt/foros/server/bin
*/15 * * * * aduser $bin once >>$LOG_FILE 2>&1
EOF
  chmod 644 "$CRON_FILE"
  log "install-cron: wrote $CRON_FILE -> $bin"
  echo "OK: cron installed ($CRON_FILE)"
}

main() {
  local cmd="${1:-}"
  case "$cmd" in
    once) cmd_once ;;
    seed-sample) seed_sample ;;
    status) cmd_status ;;
    install-cron) cmd_install_cron ;;
    -h|--help|help) usage 0 ;;
    *) usage 1 ;;
  esac
}

main "$@"
