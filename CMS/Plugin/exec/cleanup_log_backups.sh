#!/bin/bash
# TTL and disk-pressure cleanup for SyncLogs local backups (Out/<Log>_ dirs).
#
# TTL applies to all backup files. Disk-pressure cleanup deletes oldest files
# only from non-protected backups (never Impression / Click / AdvertiserAction).
#
# Env overrides:
#   LOG_BACKUP_ROOT            default /opt/foros/server/var/log
#   LOG_BACKUP_TTL_DAYS        default 35
#   LOG_BACKUP_DISK_PCT        default 90 (trigger when df Use% >= this)
#   LOG_BACKUP_MIN_AVAIL_GB    default 40 (also trigger when avail < this)
#   LOG_BACKUP_TARGET_PCT      default 85 (stop pressure cleanup at Use% <= this)
#   LOG_BACKUP_MIN_INTERVAL_SEC default 3600
#   LOG_BACKUP_STAMP           default /var/tmp/cleanup_log_backups.stamp
#   LOG_BACKUP_LOCK            default /var/tmp/cleanup_log_backups.lock
#   LOG_BACKUP_DRY_RUN         default 0

set -euo pipefail

ROOT="${LOG_BACKUP_ROOT:-/opt/foros/server/var/log}"
TTL_DAYS="${LOG_BACKUP_TTL_DAYS:-35}"
DISK_PCT="${LOG_BACKUP_DISK_PCT:-90}"
MIN_AVAIL_GB="${LOG_BACKUP_MIN_AVAIL_GB:-40}"
TARGET_PCT="${LOG_BACKUP_TARGET_PCT:-85}"
MIN_INTERVAL_SEC="${LOG_BACKUP_MIN_INTERVAL_SEC:-3600}"
STAMP="${LOG_BACKUP_STAMP:-/var/tmp/cleanup_log_backups.stamp}"
LOCK="${LOG_BACKUP_LOCK:-/var/tmp/cleanup_log_backups.lock}"
DRY_RUN="${LOG_BACKUP_DRY_RUN:-0}"

# Backup dir basenames that disk-pressure cleanup must not touch.
PROTECTED_REGEX='/(Impression|Click|AdvertiserAction)(\.ram)?_/'

is_protected_path() {
  [[ "$1" =~ $PROTECTED_REGEX ]]
}

remove_file() {
  local f="$1"
  if [ "$DRY_RUN" = "1" ]; then
    echo "dry-run rm $f"
    return 0
  fi
  rm -f -- "$f"
}

# Non-blocking lock: SyncLogs can call this from many threads.
exec 9>"$LOCK"
if ! flock -n 9; then
  exit 0
fi

now=$(date +%s)
if [ -f "$STAMP" ]; then
  stamp_mtime=$(stat -c %Y "$STAMP" 2>/dev/null || stat -f %m "$STAMP")
  if [ $((now - stamp_mtime)) -lt "$MIN_INTERVAL_SEC" ]; then
    exit 0
  fi
fi
# Claim the interval before work so concurrent waiters exit quickly.
touch "$STAMP" || true

if [ ! -d "$ROOT" ]; then
  exit 0
fi

# Collect SyncLogs backup directories: .../Out/<Name>_
backup_dirs=()
while IFS= read -r -d '' d; do
  backup_dirs+=("$d")
done < <(find "$ROOT" -type d -path '*/Out/*_' -print0 2>/dev/null)

# --- TTL: delete files older than TTL_DAYS in every backup dir ---
if [ "$TTL_DAYS" -gt 0 ] && [ "${#backup_dirs[@]}" -gt 0 ]; then
  for d in "${backup_dirs[@]}"; do
    while IFS= read -r -d '' f; do
      remove_file "$f"
    done < <(find "$d" -type f -mtime "+${TTL_DAYS}" -print0 2>/dev/null)
  done
fi

df_line=$(df -P "$ROOT" | awk 'NR==2 {print $4, $5}')
avail_kb=$(echo "$df_line" | awk '{print $1}')
use_pct=$(echo "$df_line" | awk '{gsub(/%/,"",$2); print $2}')
avail_gb=$((avail_kb / 1024 / 1024))

need_pressure=0
if [ "$use_pct" -ge "$DISK_PCT" ]; then
  need_pressure=1
fi
if [ "$avail_gb" -lt "$MIN_AVAIL_GB" ]; then
  need_pressure=1
fi

if [ "$need_pressure" -eq 0 ] || [ "${#backup_dirs[@]}" -eq 0 ]; then
  exit 0
fi

# Oldest-first candidates from non-protected backup dirs.
candidates_file=$(mktemp)
trap 'rm -f "$candidates_file"' EXIT

for d in "${backup_dirs[@]}"; do
  if is_protected_path "$d/"; then
    continue
  fi
  # "%T@ %p" → epoch path; sort numerically by mtime.
  find "$d" -type f -printf '%T@ %p\n' 2>/dev/null >>"$candidates_file" || true
done

if [ ! -s "$candidates_file" ]; then
  exit 0
fi

while read -r _mtime fpath; do
  [ -n "$fpath" ] || continue
  [ -f "$fpath" ] || continue
  remove_file "$fpath"

  df_line=$(df -P "$ROOT" | awk 'NR==2 {print $4, $5}')
  avail_kb=$(echo "$df_line" | awk '{print $1}')
  use_pct=$(echo "$df_line" | awk '{gsub(/%/,"",$2); print $2}')
  avail_gb=$((avail_kb / 1024 / 1024))

  if [ "$use_pct" -le "$TARGET_PCT" ] && [ "$avail_gb" -ge "$MIN_AVAIL_GB" ]; then
    break
  fi
done < <(sort -n "$candidates_file")

exit 0
