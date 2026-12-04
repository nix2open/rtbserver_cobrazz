#!/usr/bin/python3.12
"""CSV adapter: InventorySample FE log → inventory_events_sample."""

from __future__ import annotations

import csv
import sys

OUT_FIELDS = [
  'event_time',
  'request_id',
  'sample_rate',
  'sample_tier',
  'ssp_id',
  'inventory_type',
  'country',
  'region',
  'device_type',
  'os',
  'ad_format',
  'size',
  'publisher_id',
  'domain',
  'app_bundle',
  'tag_id',
  'user_known',
  'deal_id',
  'bidfloor_cur',
  'bidfloor',
  'uid_hash',
  'make',
  'model',
  'os_version',
  'carrier',
  'language',
  'connection_type',
  'api',
  'auction_type',
  'private_auction',
  'instl',
  'rewarded',
  'skippable',
  'video_placement',
  'secure',
  'has_device_id',
]

# Legacy FE rows (pre-expand) have 21 data columns after Timestamp...UidHash.
LEGACY_COLS = 21
EXPANDED_COLS = 36


def normalize_country(value: str) -> str:
  v = (value or '').strip().upper()
  if v in ('RUS', 'RUSSIA'):
    return 'RU'
  if len(v) >= 2:
    return v[:2]
  return ''


def normalize_domain(value: str) -> str:
  v = (value or '').strip().lower()
  if '://' in v:
    v = v.split('://', 1)[1]
  v = v.split('/', 1)[0]
  if ':' in v:
    v = v.split(':', 1)[0]
  if v.startswith('www.'):
    v = v[4:]
  return v


def _cell(row: list[str], idx: int, default: str = '') -> str:
  if idx < len(row):
    return row[idx]
  return default


def main(argv: list[str]) -> int:
  writer = csv.writer(sys.stdout)
  writer.writerow(OUT_FIELDS)
  for path in argv[1:]:
    with open(path, 'r', encoding='utf-8', errors='replace') as fh:
      reader = csv.reader(fh)
      header = next(reader, None)
      if not header:
        continue
      for row in reader:
        if len(row) < LEGACY_COLS:
          continue
        out = [
          _cell(row, 0),
          _cell(row, 1),
          _cell(row, 2),
          _cell(row, 3),
          _cell(row, 4),
          _cell(row, 5),
          normalize_country(_cell(row, 6)),
          _cell(row, 7),
          _cell(row, 8),
          _cell(row, 9),
          _cell(row, 10),
          _cell(row, 11),
          _cell(row, 12),
          normalize_domain(_cell(row, 13)),
          _cell(row, 14),
          _cell(row, 15),
          _cell(row, 16) or '0',
          _cell(row, 17),
          _cell(row, 18) or 'RUB',
          _cell(row, 19) or '0',
          _cell(row, 20) or '0',
        ]
        # Expanded dims: empty for legacy files until FE ≥ this release.
        for i in range(LEGACY_COLS, EXPANDED_COLS):
          out.append(_cell(row, i))
        writer.writerow(out)
  return 0


if __name__ == '__main__':
  raise SystemExit(main(sys.argv))
