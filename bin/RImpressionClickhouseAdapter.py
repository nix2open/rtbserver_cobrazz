#!/usr/bin/python3.12

import sys
import csv
import argparse
import json

if __name__ == "__main__":
  parser = argparse.ArgumentParser(description='Default yolo11 model training script.')
  parser.add_argument('filename', nargs='+')
  args = parser.parse_args()

  # Column order for ClickHouse RImpression insert.
  # Indices refer to ResearchImpression CSV (see LogCommons/ResearchLogs.hpp).
  # CSV variants by width:
  #   legacy:           ... WinPrice, Viewability, PageKeywords, Expected, Additional  (len < 33)
  #   +ActualPubPayout: ... WinPrice, ActualPubPayout, Viewability, ...               (len >= 33)
  #   +AfterCoef:       ... WinPrice, ActualPubPayout, AfterCoef, Viewability, ...    (len >= 34)
  field_names = [
    'request_id',
    'timestamp',
    'device',
    'ip',
    'uid',
    'url',
    'publisher_id',
    'tag_id',
    'etag',
    'campaign_id',
    'ccg_id',
    'ccid',
    'geo_ch',
    'user_ch',
    'imp_ch',
    'bid_price',
    'bid_floor',
    'alg_id',
    'size_id',
    'colo_id',
    'predicted_ctr',
    'campaign_freq',
    'cr_alg_id',
    'predicted_cr',
    'win_price',
    'actual_pub_payout',
    'after_coef',
    'viewability',
    'ssp_tag_id',
    'ssp_ctr',
    'ssp_viewability',
    'ssp_vtr',
    'page_keywords',
    'expected_post_actions',
  ]
  fixed_index = {
    'request_id': 1,
    'timestamp': 0,
    'device': 3,
    'ip': 4,
    'uid': 6,
    'url': 7,
    'publisher_id': 8,
    'tag_id': 9,
    'etag': 10,
    'campaign_id': 11,
    'ccg_id': 12,
    'ccid': 13,
    'geo_ch': 14,
    'user_ch': 15,
    'imp_ch': 16,
    'bid_price': 17,
    'bid_floor': 18,
    'alg_id': 19,
    'size_id': 20,
    'colo_id': 21,
    'predicted_ctr': 22,
    'campaign_freq': 23,
    'cr_alg_id': 24,
    'predicted_cr': 25,
    'win_price': 27,
  }
  additional_info_field_map = {
    'ssp_tag_id': 'ssp_tag_id',
    'ssp_ctr': 'ctr',
    'ssp_viewability': 'viewability',
    'ssp_vtr': 'vtr',
  }

  writer = csv.writer(sys.stdout)
  writer.writerow(field_names)

  for read_file in args.filename:
    with open(read_file, 'r') as infile:
      it = iter(csv.reader(infile))
      next(it)  # skip header - it contains problem
      for row in it:
        additional_info = {}
        has_after_coef = len(row) >= 34
        has_actual_pub_payout = len(row) >= 33
        if has_after_coef:
          actual_pub_payout = row[28] if len(row) > 28 else ''
          after_coef = row[29] if len(row) > 29 else ''
          viewability = row[30] if len(row) > 30 else ''
          page_keywords = row[31] if len(row) > 31 else ''
          expected_post_actions = row[32] if len(row) > 32 else ''
        elif has_actual_pub_payout:
          actual_pub_payout = row[28] if len(row) > 28 else ''
          after_coef = ''
          viewability = row[29] if len(row) > 29 else ''
          page_keywords = row[30] if len(row) > 30 else ''
          expected_post_actions = row[31] if len(row) > 31 else ''
        else:
          actual_pub_payout = ''
          after_coef = ''
          viewability = row[28] if len(row) > 28 else ''
          page_keywords = row[29] if len(row) > 29 else ''
          expected_post_actions = row[30] if len(row) > 30 else ''

        if row:
          additional_info_raw = row[-1].strip()
          if additional_info_raw:
            try:
              additional_info = json.loads(additional_info_raw)
            except json.JSONDecodeError:
              additional_info = {}

        values = []
        for field_name in field_names:
          if field_name in fixed_index:
            idx = fixed_index[field_name]
            values.append(row[idx] if idx < len(row) else '')
          elif field_name == 'actual_pub_payout':
            values.append(actual_pub_payout)
          elif field_name == 'after_coef':
            values.append(after_coef)
          elif field_name == 'viewability':
            values.append(viewability)
          elif field_name == 'page_keywords':
            values.append(page_keywords)
          elif field_name == 'expected_post_actions':
            actions = expected_post_actions.split(',') if expected_post_actions else []
            values.append("['" + "','".join(actions) + "']" if actions else '[]')
          else:
            values.append(additional_info.get(additional_info_field_map[field_name], ''))
        writer.writerow(values)
