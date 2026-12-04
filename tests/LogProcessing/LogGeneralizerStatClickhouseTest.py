#!/usr/bin/env python3

import csv
import importlib.util
import io
import pathlib
import subprocess
import sys
import tempfile
import unittest


REPOSITORY_ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_module(name, relative_path):
  module_path = REPOSITORY_ROOT / relative_path
  spec = importlib.util.spec_from_file_location(name, module_path)
  module = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(module)
  return module


STAT_TABLES = load_module(
  'LogGeneralizerStatTables', 'bin/LogGeneralizerStatTables.py')


class LogGeneralizerStatTablesTest(unittest.TestCase):
  def test_registry_covers_dual_write_tables(self):
    self.assertEqual(len(STAT_TABLES.LOG_GENERALIZER_STAT_TABLES), 37)
    prefixes = {row['file_prefix'] for row in STAT_TABLES.LOG_GENERALIZER_STAT_TABLES}
    self.assertIn('RequestStatsHourlyCH', prefixes)
    self.assertIn('CmpStatsCH', prefixes)
    self.assertIn('ChannelPerformanceCH', prefixes)

  def test_summing_order_by_contains_all_dimensions(self):
    row = next(
      item for item in STAT_TABLES.LOG_GENERALIZER_STAT_TABLES
      if item['table'] == 'RequestStatsHourly')
    order_by = row['create_table_query'].split('ORDER BY ', 1)[1]
    self.assertIn('delivery_threshold', order_by)
    self.assertIn('geo_channel_id', order_by)
    self.assertIn('SummingMergeTree', row['create_table_query'])
    self.assertIn("PARTITION BY toYYYYMM(toDate(sdate))", row['create_table_query'])

  def test_action_stats_uses_merge_tree(self):
    row = next(
      item for item in STAT_TABLES.LOG_GENERALIZER_STAT_TABLES
      if item['table'] == 'ActionStats')
    self.assertIn('ENGINE = MergeTree', row['create_table_query'])


class LogGeneralizerStatAdapterTest(unittest.TestCase):
  def test_preserves_header_for_csv_with_names(self):
    adapter = REPOSITORY_ROOT / 'bin' / 'LogGeneralizerStatClickhouseAdapter.py'
    with tempfile.TemporaryDirectory() as temp_dir:
      path = pathlib.Path(temp_dir) / 'RequestStatsHourlyCH_20240101120000.csv'
      with path.open('w', newline='') as handle:
        writer = csv.writer(handle)
        writer.writerow(['sdate', 'colo_id', 'imp'])
        writer.writerow(['2024-01-01 12:00:00', '1', '10'])
      result = subprocess.run(
        [sys.executable, str(adapter), str(path)],
        universal_newlines=True,
        capture_output=True,
        check=True)
    rows = list(csv.reader(io.StringIO(result.stdout)))
    self.assertEqual(rows[0], ['sdate', 'colo_id', 'imp'])
    self.assertEqual(rows[1], ['2024-01-01 12:00:00', '1', '10'])


if __name__ == '__main__':
  unittest.main()
