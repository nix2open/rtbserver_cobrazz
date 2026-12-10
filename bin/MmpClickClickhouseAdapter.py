#!/usr/bin/python3.12
"""CSV adapter: MmpClick FE log → default.mmp_clicks."""

import csv
import sys

OUT_FIELDS = [
  'click_time',
  'click_id',
  'request_id',
  'cloud_id',
  'adv_account_id',
  'campaign_id',
  'ccg_id',
  'cc_id',
  'tag_id',
  'colo_id',
  'source_id',
  'uid',
  'idfa',
  'gaid',
  'app_id',
  'creative_id',
]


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
        if len(row) < 16:
          continue
        writer.writerow(row[:16])
  return 0


if __name__ == '__main__':
  raise SystemExit(main(sys.argv))
