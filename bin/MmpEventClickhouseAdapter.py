#!/usr/bin/python3.12
"""CSV adapter: MmpEvent FE log → default.mmp_events."""

import csv
import sys

OUT_FIELDS = [
  'ingest_time',
  'event_time',
  'install_time',
  'mmp_id',
  'cloud_id',
  'click_id',
  'event_name',
  'event_value',
  'transaction_id',
  'match_type',
  'app_id',
  'app_name',
  'idfa',
  'gaid',
  'oaid',
  'advertising_id',
  'ip',
  'os',
  'lang',
  'wifi',
  'campaign_name',
  'campaign_id_ext',
  'site_id_ext',
  'revenue',
  'currency',
  'is_impression_based',
  'is_attributed',
  'is_organic',
  'is_retargeting',
  'is_rejected',
  'blocked_reason',
  'blocked_sub_reason',
  'blocked_reason_value',
  'join_status',
  'is_duplicate',
  'request_id',
  'cc_id',
  'ccg_id',
  'campaign_id',
  'adv_account_id',
  'tag_id',
  'colo_id',
  'uid',
  'click_time',
  'action_id',
  'http_status',
  'connector_version',
  'raw_query',
]


def nullify(value):
  if value is None or value == '' or value == '\\N':
    return '\\N'
  return value


def main(argv):
  writer = csv.writer(sys.stdout)
  writer.writerow(OUT_FIELDS)
  for path in argv[1:]:
    with open(path, 'r', encoding='utf-8', errors='replace') as fh:
      reader = csv.reader(fh)
      header = next(reader, None)
      if not header:
        continue
      for row in reader:
        if len(row) < 48:
          continue
        out = list(row[:48])
        out[2] = nullify(out[2])  # install_time
        out[43] = nullify(out[43])  # click_time
        writer.writerow(out)
  return 0


if __name__ == '__main__':
  raise SystemExit(main(sys.argv))
