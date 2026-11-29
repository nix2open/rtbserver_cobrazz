#!/usr/bin/python3.12

import argparse
import csv
import sys

# Column names must match default.BidCost for FORMAT CSVWithNames.
OUT_FIELDS = [
  'timestamp',
  'tag_id',
  'ext_tag_id',
  'url',
  'cost',
  'unverified_imps',
  'imps',
  'clicks',
]


if __name__ == '__main__':
  parser = argparse.ArgumentParser(description='BidCost ClickHouse adapter.')
  parser.add_argument('filename', nargs='+')
  args = parser.parse_args()

  writer = csv.writer(sys.stdout)
  writer.writerow(OUT_FIELDS)

  for read_file in args.filename:
    with open(read_file, 'r', newline='', encoding='utf-8', errors='replace') as infile:
      reader = csv.reader(infile)
      header = next(reader, None)
      if not header:
        continue
      for row in reader:
        if len(row) < 8:
          continue
        writer.writerow(row[:8])
