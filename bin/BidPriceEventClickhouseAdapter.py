#!/usr/bin/python3.12
"""CSV adapter: BidPriceEvent FE log → bid_price_events."""

import csv
import sys

OUT_FIELDS = [
  'event_time',
  'request_id',
  'source_id',
  'tag_id',
  'size',
  'format',
  'country',
  'device_type',
  'at',
  'bidfloor',
  'pub_payout_price',
  'original_price',
  'model_price',
  'has_model_price',
  'sent_price',
  'mode',
  'percent',
  'bucket',
  'reason',
  'engine_version',
  'won',
]


def normalize_country(value):
  v = (value or '').strip().upper()
  if v in ('RUS', 'RUSSIA'):
    return 'RU'
  if len(v) >= 2:
    return v[:2]
  return ''


def main(argv):
  writer = csv.writer(sys.stdout)
  writer.writerow(OUT_FIELDS)
  for path in argv[1:]:
    with open(path, 'r', encoding='utf-8', errors='replace') as fh:
      reader = csv.reader(fh)
      header = next(reader, None)
      if not header:
        continue
      has_engine = header and 'EngineVersion' in header
      has_pub_payout = header and 'PubPayoutPrice' in header
      # Column layout (new):
      # 0 Timestamp … 8 At, 9 Bidfloor, 10 PubPayoutPrice, 11 OriginalPrice,
      # 12 ModelPrice, 13 HasModelPrice, 14 SentPrice, 15 Mode, 16 Percent,
      # 17 Bucket, 18 Reason, 19 EngineVersion, 20 Won
      # Old without PubPayoutPrice: OriginalPrice at 10, … EngineVersion at 18, Won at 19
      # Older without EngineVersion: Won at 18
      for row in reader:
        if has_pub_payout:
          need = 21 if has_engine else 20
          if len(row) < need:
            continue
          pub_payout = row[10] or '0'
          original = row[11] or '0'
          model = row[12] or '0'
          has_model = row[13] or '0'
          sent = row[14] or '0'
          mode = row[15]
          percent = row[16] or '0'
          bucket = row[17]
          reason = row[18]
          if has_engine:
            engine_version = row[19] or '0'
            won = row[20] if row[20] != '' else '-1'
          else:
            engine_version = '0'
            won = row[19] if row[19] != '' else '-1'
        else:
          pub_payout = '0'
          if has_engine:
            if len(row) < 20:
              continue
            original = row[10] or '0'
            model = row[11] or '0'
            has_model = row[12] or '0'
            sent = row[13] or '0'
            mode = row[14]
            percent = row[15] or '0'
            bucket = row[16]
            reason = row[17]
            engine_version = row[18] or '0'
            won = row[19] if row[19] != '' else '-1'
          else:
            if len(row) < 19:
              continue
            original = row[10] or '0'
            model = row[11] or '0'
            has_model = row[12] or '0'
            sent = row[13] or '0'
            mode = row[14]
            percent = row[15] or '0'
            bucket = row[16]
            reason = row[17]
            engine_version = '0'
            won = row[18] if row[18] != '' else '-1'
        writer.writerow([
          row[0],
          row[1],
          row[2],
          row[3],
          row[4],
          row[5],
          normalize_country(row[6]),
          row[7],
          row[8] if row[8] != '' else '-1',
          row[9] or '0',
          pub_payout,
          original,
          model,
          has_model,
          sent,
          mode,
          percent,
          bucket,
          reason,
          engine_version,
          won,
        ])
  return 0


if __name__ == '__main__':
  raise SystemExit(main(sys.argv))
