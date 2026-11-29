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
]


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
        if len(row) < 21:
          continue
        writer.writerow([
          row[0],
          row[1],
          row[2],
          row[3],
          row[4],
          row[5],
          normalize_country(row[6]),
          row[7],
          row[8],
          row[9],
          row[10],
          row[11],
          row[12],
          normalize_domain(row[13]),
          row[14],
          row[15],
          row[16] or '0',
          row[17],
          row[18] or 'RUB',
          row[19] or '0',
          row[20] or '0',
        ])
  return 0


if __name__ == '__main__':
  raise SystemExit(main(sys.argv))
