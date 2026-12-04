-- Rebuild inventory_planning_filter_dict from inventory_events_sample (OpenRTB-correct dims).
-- Do NOT use v_inventory_planning_daily here: wins backfill currently stores colo/device ids.
-- Truncate first so stale colo/numeric device ids from older refreshes do not linger.

TRUNCATE TABLE IF EXISTS default.inventory_planning_filter_dict;

INSERT INTO default.inventory_planning_filter_dict
SELECT
  raw.dim,
  raw.value,
  if(empty(ifNull(lab.label, '')), raw.value, lab.label) AS label,
  raw.bid_requests,
  now() AS refreshed_at
FROM
(
  SELECT 'ssp_id' AS dim, toString(ssp_id) AS value, toUInt64(count()) AS bid_requests
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY ssp_id

  UNION ALL
  SELECT 'inventory_type', toString(inventory_type), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY inventory_type

  UNION ALL
  SELECT 'publisher_id', toString(publisher_id), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY publisher_id

  UNION ALL
  SELECT 'domain', toString(domain), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY domain

  UNION ALL
  SELECT 'app_bundle', toString(app_bundle), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY app_bundle

  UNION ALL
  SELECT 'tag_id', toString(tag_id), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY tag_id

  UNION ALL
  SELECT 'country', toString(country), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY country

  UNION ALL
  SELECT 'region', toString(region), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY region

  UNION ALL
  SELECT 'device_type', toString(device_type), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY device_type

  UNION ALL
  SELECT 'os', toString(os), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY os

  UNION ALL
  SELECT 'ad_format', toString(ad_format), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY ad_format

  UNION ALL
  SELECT 'size', toString(size), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY size

  UNION ALL
  SELECT 'user_known', toString(user_known), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY user_known

  UNION ALL
  SELECT 'deal_id', toString(deal_id), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY deal_id

  UNION ALL
  SELECT 'bidfloor_cur', toString(bidfloor_cur), toUInt64(count())
  FROM default.inventory_events_sample
  WHERE event_date >= today() - 13
  GROUP BY bidfloor_cur

  UNION ALL SELECT 'make', toString(make), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY make
  UNION ALL SELECT 'model', toString(model), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY model
  UNION ALL SELECT 'os_version', toString(os_version), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY os_version
  UNION ALL SELECT 'carrier', toString(carrier), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY carrier
  UNION ALL SELECT 'language', toString(language), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY language
  UNION ALL SELECT 'connection_type', toString(connection_type), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY connection_type
  UNION ALL SELECT 'api', toString(api), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY api
  UNION ALL SELECT 'auction_type', toString(auction_type), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY auction_type
  UNION ALL SELECT 'private_auction', toString(private_auction), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY private_auction
  UNION ALL SELECT 'instl', toString(instl), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY instl
  UNION ALL SELECT 'rewarded', toString(rewarded), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY rewarded
  UNION ALL SELECT 'skippable', toString(skippable), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY skippable
  UNION ALL SELECT 'video_placement', toString(video_placement), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY video_placement
  UNION ALL SELECT 'secure', toString(secure), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY secure
  UNION ALL SELECT 'has_device_id', toString(has_device_id), toUInt64(count())
  FROM default.inventory_events_sample WHERE event_date >= today() - 13 GROUP BY has_device_id
) AS raw
LEFT JOIN
(
  SELECT dim, value, any(label) AS label
  FROM default.inventory_planning_dim_labels
  GROUP BY dim, value
) AS lab ON raw.dim = lab.dim AND raw.value = lab.value
WHERE raw.value != '';
