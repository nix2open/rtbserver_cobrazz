#!/usr/bin/python3.12

import argparse
import csv
import datetime
import sys

# Column names must match default.RGeo for FORMAT CSVWithNames.
OUT_FIELDS = [
  'date',
  'ip',
  'source',
  'latitude',
  'longitude',
  'type',
  'country',
  'region',
  'city',
]


if __name__ == '__main__':
  parser = argparse.ArgumentParser(description='Geo ClickHouse adapter.')
  parser.add_argument('--date', required=True)
  parser.add_argument('filename', nargs='+')
  args = parser.parse_args()

  month = datetime.datetime.strptime(args.date, '%Y-%m-%d').date().replace(day=1)

  writer = csv.writer(sys.stdout)
  writer.writerow(OUT_FIELDS)

  for read_file in args.filename:
    with open(read_file, 'r', newline='', encoding='utf-8', errors='replace') as infile:
      reader = csv.reader(infile)
      header = next(reader, None)
      if not header:
        continue
      for row in reader:
        if not row:
          continue
        writer.writerow([month.isoformat()] + row)
