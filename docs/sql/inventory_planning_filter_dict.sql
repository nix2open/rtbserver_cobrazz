-- Daily filter dictionaries for Inventory Planning UI dropdowns.
-- Source of truth for values: inventory_events_sample (OpenRTB-mapped dims).
-- Target: click00 / default

CREATE TABLE IF NOT EXISTS default.inventory_planning_dim_labels
(
  dim LowCardinality(String),
  value String,
  label String
)
ENGINE = ReplacingMergeTree
ORDER BY (dim, value);

CREATE TABLE IF NOT EXISTS default.inventory_planning_filter_dict
(
  dim LowCardinality(String),
  value String,
  label String,
  bid_requests UInt64,
  refreshed_at DateTime
)
ENGINE = ReplacingMergeTree(refreshed_at)
ORDER BY (dim, value)
TTL refreshed_at + INTERVAL 14 DAY DELETE;

-- SSP source_id → human names
INSERT INTO default.inventory_planning_dim_labels (dim, value, label) VALUES
  ('ssp_id', 'btw', 'Between'),
  ('ssp_id', 'moevideo', 'MoeVideo'),
  ('ssp_id', 'buz', 'Buzzoola'),
  ('ssp_id', 'slt', 'Solta'),
  ('ssp_id', 'sape', 'Sape'),
  ('ssp_id', 'adr', 'AdRiver'),
  ('ssp_id', 'umg', 'UMG'),
  ('ssp_id', 'silvermob', 'SilverMob'),
  ('ssp_id', 'otm', 'OTM'),
  ('ssp_id', 'giraff', 'Giraffe'),
  ('ssp_id', 'solta', 'Solta'),
  ('ssp_id', 'gnezdo', 'Gnezdo'),
  ('ssp_id', 'astra', 'Astra'),
  ('ssp_id', 'combnt', 'Combinate'),
  ('ssp_id', 'adlooksm', 'Adlook SM'),
  ('ssp_id', 'bidvol', 'Bidvol'),
  ('ssp_id', 'adlook', 'Adlook'),
  ('ssp_id', 'advertonic', 'Advertonic'),
  ('ssp_id', 'ctrl', 'Ctrl'),
  ('ssp_id', 'vtochku', 'Vtochku'),
  ('ssp_id', 'teltrgt', 'TelTarget');

-- Ad format (imp.banner / video / native)
INSERT INTO default.inventory_planning_dim_labels (dim, value, label) VALUES
  ('ad_format', 'vast', 'Video (VAST)'),
  ('ad_format', 'html', 'Banner (HTML)'),
  ('ad_format', 'native', 'Native'),
  ('ad_format', 'audio', 'Audio'),
  ('ad_format', 'banner', 'Banner'),
  ('ad_format', 'video', 'Video');

-- OpenRTB / AdCOM device types (already English in sample; keep RU-friendly aliases)
INSERT INTO default.inventory_planning_dim_labels (dim, value, label) VALUES
  ('device_type', 'Phone', 'Phone'),
  ('device_type', 'Personal Computer', 'Desktop / PC'),
  ('device_type', 'Connected TV', 'Connected TV'),
  ('device_type', 'Mobile/Tablet - General', 'Mobile/Tablet'),
  ('device_type', 'Tablet', 'Tablet'),
  ('device_type', 'Set Top Box', 'Set Top Box'),
  ('device_type', 'Connected Device', 'Connected Device'),
  ('device_type', 'Unknown', 'Unknown'),
  ('device_type', 'OOH Device', 'OOH Device');

-- OS from UA / device.os
INSERT INTO default.inventory_planning_dim_labels (dim, value, label) VALUES
  ('os', 'android', 'Android'),
  ('os', 'windows', 'Windows'),
  ('os', 'iphone', 'iOS (iPhone)'),
  ('os', 'ipad', 'iOS (iPad)'),
  ('os', 'mac os x', 'macOS'),
  ('os', 'linux', 'Linux'),
  ('os', 'mobile os', 'Mobile OS'),
  ('os', 'webos', 'webOS');

-- Publisher accounts still useful for account-level cuts
INSERT INTO default.inventory_planning_dim_labels (dim, value, label) VALUES
  ('publisher_id', '11030', 'MoeVideo'),
  ('publisher_id', '10644', 'Moe Video Direct'),
  ('publisher_id', '12411', 'MoeVideo Outstream'),
  ('publisher_id', '10885', 'Between-X Видео'),
  ('publisher_id', '6913', 'Between-X Баннеры'),
  ('publisher_id', '12461', 'Between-X Баннеры предикт'),
  ('publisher_id', '12493', 'Between-X CTV');
