#!/usr/bin/python3.12

"""Pass-through adapter: keep CSV header for CSVWithNames insert."""

import argparse
import sys


def main():
  parser = argparse.ArgumentParser(
    description='LogGeneralizer stats ClickHouse adapter.')
  parser.add_argument('filename', nargs='+')
  args = parser.parse_args()

  header_written = False
  for read_file in args.filename:
    with open(read_file, 'r', newline='') as infile:
      header = infile.readline()
      if not header:
        continue
      if not header_written:
        sys.stdout.write(header)
        if not header.endswith('\n'):
          sys.stdout.write('\n')
        header_written = True
      for line in infile:
        sys.stdout.write(line)


if __name__ == '__main__':
  main()
