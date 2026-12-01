#!/usr/bin/python3.12
"""CSV adapter: BidPriceWin Track log → bid_price_wins."""

import csv
import sys

OUT_FIELDS = [
  'event_time',
  'request_id',
  'source_id',
  'win_price',
  'engine_version',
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
        if len(row) < 5:
          continue
        writer.writerow([
          row[0],
          row[1],
          row[2],
          row[3] or '0',
          row[4] or '0',
        ])
  return 0


if __name__ == '__main__':
  raise SystemExit(main(sys.argv))
