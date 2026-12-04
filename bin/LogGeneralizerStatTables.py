# -*- coding: utf-8 -*-
"""ClickHouse DDL registry for LogGeneralizer dual-write stats."""

METRICS = {
  'action_request_count', 'cur_value', 'unique_users', 'text_unique_users',
  'display_unique_users', 'auctions_lost', 'imps', 'imp', 'imp_unverified',
  'clicks', 'actions', 'adv_amount', 'adv_comm_amount', 'pub_amount_adv',
  'requests', 'users_count', 'sum_ecpm', 'active_user_count', 'total_user_count',
  'hits', 'hits_urls', 'hits_kws', 'hits_search_kws', 'hits_url_kws', 'revenue',
  'impops_user_count', 'imps_user_count', 'imps_value', 'imps_other',
  'imps_other_user_count', 'imps_other_value', 'impops_no_imp',
  'impops_no_imp_user_count', 'impops_no_imp_value', 'users_regular',
  'users_from_now', 'user_count', 'impops', 'cmp_amount', 'adv_amount_cmp',
  'cmp_amount_global', 'pub_amount', 'isp_amount', 'pub_comm_amount',
  'adv_invoice_comm_amount', 'isp_amount_adv', 'visits', 'visits_with_bounce',
  'visits_robot', 'visits_robot_available', 'session_time_sum', 'page_views',
  'new_user_visits', 'reporting_visits', 'video_start', 'video_view', 'video_q1',
  'video_mid', 'video_q3', 'video_complete', 'video_skip', 'video_pause',
  'video_mute', 'video_unmute', 'video_resume', 'video_fullscreen', 'video_error',
  'visibility', 'viewability', 'network_unique_users', 'profiling_unique_users',
  'unique_hids', 'imps_verified', 'page_loads', 'utilized_page_loads',
  'hits_empty_page', 'count', 'pub_comm_amount_adv', 'adv_payable_comm_amount',
  'actual_pub_payout',
}

DATETIME_COLS = {
  'sdate', 'pub_sdate', 'action_date', 'imp_date', 'click_date',
  'last_channel_update', 'last_campaign_update', 'yandex_event_date',
}
DATE_COLS = {
  'adv_sdate', 'isp_sdate', 'global_sdate', 'create_date', 'last_appearance_date',
}
LC_STRING = {
  'country_code', 'user_status', 'ccg_type', 'channel_type', 'browser', 'os',
  'result', 'source', 'software_version', 'creative_size', 'tag_group', 'tag_size',
  'property_name', 'ct', 'curct',
}
BOOL_COLS = {'walled_garden', 'fraud_correction', 'fraud', 'test', 'hid_profile'}
STRING_COLS = {
  'action_referrer_url', 'request_id', 'order_id', 'expression', 'host_name',
  'search_term', 'user_agent', 'property_value', 'ext_tag_id', 'domain',
  'channels', 'platforms',
}
DECIMAL_COLS = {
  'cur_value', 'adv_amount', 'adv_comm_amount', 'pub_amount_adv', 'revenue',
  'sum_ecpm', 'imps_value', 'imps_other_value', 'impops_no_imp_value', 'ecpm',
  'delivery_threshold', 'cmp_amount', 'adv_amount_cmp', 'cmp_amount_global',
  'pub_amount', 'isp_amount', 'pub_comm_amount', 'adv_invoice_comm_amount',
  'isp_amount_adv', 'pub_comm_amount_adv', 'adv_payable_comm_amount',
  'actual_pub_payout',
}

RAW = [
("ActionRequestsCH", "ActionRequests", "action_date,colo_id,action_id,country_code,action_referrer_url,user_status,action_request_count,cur_value", "summing", "action_date"),
("ActionStatsCH", "ActionStats", "action_date,colo_id,action_request_id,request_id,cc_id,action_id,tag_id,order_id,country_code,action_referrer_url,imp_date,click_date,cur_value", "merge", "action_date"),
("AdvertiserUserStatsCH", "AdvertiserUserStats", "adv_sdate,adv_account_id,last_appearance_date,unique_users,text_unique_users,display_unique_users", "summing", "adv_sdate"),
("CampaignUserStatsCH", "CampaignUserStats", "adv_sdate,colo_id,campaign_id,last_appearance_date,unique_users", "summing", "adv_sdate"),
("CcgUserStatsCH", "CcgUserStats", "adv_sdate,colo_id,ccg_id,last_appearance_date,unique_users", "summing", "adv_sdate"),
("CcStatsDailyCH", "CcStatsDaily", "adv_sdate,colo_id,cc_id,auctions_lost", "summing", "adv_sdate"),
("CcgStatsDailyCH", "CcgStatsDaily", "adv_sdate,colo_id,ccg_id,auctions_lost", "summing", "adv_sdate"),
("CcUserStatsCH", "CcUserStats", "adv_sdate,colo_id,cc_id,last_appearance_date,unique_users", "summing", "adv_sdate"),
("CcgKeywordStatsCH", "CcgKeywordStats", "sdate,colo_id,ccg_keyword_id,currency_exchange_id,cc_id,imps,clicks,adv_amount,adv_comm_amount,pub_amount_adv", "summing", "sdate"),
("CcgSelectionFailureCH", "CcgSelectionFailure", "adv_sdate,ccg_id,combination_mask,requests", "summing", "adv_sdate"),
("ChannelCountStatsCH", "ChannelCountStats", "isp_sdate,colo_id,channel_type,channel_count,users_count", "summing", "isp_sdate"),
("ChannelInventoryCH", "ChannelInventory", "sdate,colo_id,channel_id,sum_ecpm,active_user_count,total_user_count,hits,hits_urls,hits_kws,hits_search_kws,hits_url_kws", "summing", "sdate"),
("ChannelImpInventoryCH", "ChannelImpInventory", "sdate,colo_id,channel_id,ccg_type,clicks,actions,revenue,impops_user_count,imps,imps_user_count,imps_value,imps_other,imps_other_user_count,imps_other_value,impops_no_imp,impops_no_imp_user_count,impops_no_imp_value", "summing", "sdate"),
("ChannelInventoryEstimStatsCH", "ChannelInventoryEstimStats", "sdate,colo_id,channel_id,match_level,users_regular,users_from_now", "summing", "sdate"),
("ChannelOverlapUserStatsCH", "ChannelOverlapUserStats", "sdate,channel1_id,channel2_id,unique_users", "summing", "sdate"),
("ChannelPerformanceCH", "ChannelPerformance", "sdate,colo_id,channel_id,ccg_id,tag_size,requests,imps,clicks,actions,revenue", "summing", "sdate"),
("ChannelInventoryByCpmCH", "ChannelInventoryByCpm", "sdate,creative_size,country_code,channel_id,ecpm,colo_id,user_count,impops", "summing", "sdate"),
("CmpStatsCH", "CmpStats", "sdate,colo_id,cc_id,channel_rate_id,channel_id,currency_exchange_id,country_code,walled_garden,fraud_correction,tag_id,size_id,delivery_threshold,imps,clicks,cmp_amount,adv_amount_cmp,cmp_amount_global", "summing", "sdate"),
("RequestStatsHourlyCH", "RequestStatsHourly", "sdate,colo_id,cc_id,tag_id,size_id,colo_rate_id,ccg_rate_id,site_rate_id,currency_exchange_id,country_code,walled_garden,fraud_correction,num_shown,position,test,user_status,delivery_threshold,ctr_reset_id,hid_profile,geo_channel_id,device_channel_id,imp,imp_unverified,clicks,actions,adv_amount,pub_amount,isp_amount,adv_comm_amount,pub_comm_amount,adv_invoice_comm_amount,pub_amount_adv,isp_amount_adv,actual_pub_payout", "summing", "sdate"),
("PostClickStatsHourlyCH", "PostClickStatsHourly", "sdate,adv_sdate,colo_id,pub_account_id,tag_id,size_id,country_code,adv_account_id,campaign_id,ccg_id,cc_id,ccg_rate_id,colo_rate_id,site_rate_id,currency_exchange_id,delivery_threshold,num_shown,position,test,fraud,walled_garden,user_status,geo_channel_id,device_channel_id,ctr_reset_id,hid_profile,viewability,visits,visits_with_bounce,visits_robot,visits_robot_available,session_time_sum,page_views,new_user_visits,ymref_id,yandex_event_date,reporting_visits", "summing", "sdate"),
("PostImpStatsHourlyCH", "PostImpStatsHourly", "sdate,adv_sdate,colo_id,pub_account_id,tag_id,size_id,country_code,adv_account_id,campaign_id,ccg_id,cc_id,ccg_rate_id,colo_rate_id,site_rate_id,currency_exchange_id,delivery_threshold,num_shown,position,test,fraud,walled_garden,user_status,geo_channel_id,device_channel_id,ctr_reset_id,hid_profile,viewability,video_start,video_view,video_q1,video_mid,video_q3,video_complete,video_skip,video_pause,video_mute,video_unmute,video_resume,video_fullscreen,video_error,visibility", "summing", "sdate"),
("ColoStatsCH", "ColoStats", "colo_id,last_channel_update,last_campaign_update,software_version", "replacing", None),
("ColoUserStatsCH", "ColoUserStats", "isp_sdate,colo_id,create_date,last_appearance_date,unique_users,network_unique_users,profiling_unique_users,unique_hids", "summing", "isp_sdate"),
("DeviceChannelCountStatsCH", "DeviceChannelCountStats", "isp_sdate,colo_id,device_channel_id,channel_type,channel_count,users_count", "summing", "isp_sdate"),
("ExpressionPerformanceCH", "ExpressionPerformance", "sdate,colo_id,cc_id,expression,imps_verified,clicks,actions", "summing", "sdate"),
("GlobalColoUserStatsCH", "GlobalColoUserStats", "global_sdate,colo_id,create_date,last_appearance_date,unique_users,network_unique_users,profiling_unique_users,unique_hids", "summing", "global_sdate"),
("PageLoadsDailyCH", "PageLoadsDaily", "sdate,colo_id,site_id,country_code,tag_group,page_loads,utilized_page_loads", "summing", "sdate"),
("PassbackStatsCH", "PassbackStats", "sdate,colo_id,user_status,country_code,tag_id,size_id,requests", "summing", "sdate"),
("SearchEngineStatsDailyCH", "SearchEngineStatsDaily", "sdate,colo_id,search_engine_id,host_name,hits,hits_empty_page", "summing", "sdate"),
("SearchTermStatsDailyCH", "SearchTermStatsDaily", "sdate,colo_id,search_term,hits", "summing", "sdate"),
("SiteUserStatsCH", "SiteUserStats", "isp_sdate,colo_id,site_id,last_appearance_date,unique_users", "summing", "isp_sdate"),
("TagAuctionStatsCH", "TagAuctionStats", "pub_sdate,colo_id,tag_id,auction_ccg_count,requests", "summing", "pub_sdate"),
("TagPositionStatsCH", "TagPositionStats", "pub_sdate,colo_id,tag_id,top_offset,left_offset,visibility,test,requests,imps,clicks", "summing", "pub_sdate"),
("UserAgentStatsCH", "UserAgentStats", "sdate,user_agent,requests,channels,platforms", "summing", "sdate"),
("UserPropertyStatsCH", "UserPropertyStats", "sdate,colo_id,property_name,property_value,isp_sdate,user_status,requests,imps,clicks,actions,imps_unverified,profiling_requests", "summing", "sdate"),
("WebStatsCH", "WebStats", "sdate,colo_id,ct,curct,browser,os,web_operation_id,result,user_status,test,tag_id,cc_id,count,source", "summing", "sdate"),
("CcgSiteReferrerStatsCH", "CcgSiteReferrerStats", "adv_sdate,ccg_id,cc_id,site_id,ext_tag_id,domain,imps,clicks,video_start,video_view,video_q1,video_mid,video_q3,video_complete,video_skip,video_pause,video_mute,video_unmute,video_resume,video_fullscreen,video_error,adv_amount,adv_comm_amount,pub_amount_adv,pub_comm_amount_adv,adv_payable_comm_amount,isp_amount_adv", "summing", "adv_sdate"),
]


def col_type(name):
  if name in DATETIME_COLS:
    return "DateTime('UTC')"
  if name in DATE_COLS:
    return "Date"
  if name in BOOL_COLS:
    return "UInt8"
  if name in LC_STRING:
    return "LowCardinality(String)"
  if name in STRING_COLS:
    return "String"
  if name in DECIMAL_COLS or name.endswith('_amount') or name.endswith('_amount_adv') or name.endswith('_amount_global'):
    return "Decimal(38, 8)"
  return "Int64"


def build_create(table, header, engine, part_col):
  cols = header.split(',')
  dims = [c for c in cols if c not in METRICS]
  col_lines = [f"{c} {col_type(c)}" for c in cols]
  if engine == 'summing':
    eng = 'SummingMergeTree'
  elif engine == 'replacing':
    eng = 'ReplacingMergeTree'
  else:
    eng = 'MergeTree'
  parts = [
    f"CREATE TABLE IF NOT EXISTS {table} (",
    ", ".join(col_lines),
    f") ENGINE = {eng}",
  ]
  if part_col:
    if part_col in DATE_COLS:
      parts.append(f"PARTITION BY toYYYYMM({part_col})")
    else:
      parts.append(f"PARTITION BY toYYYYMM(toDate({part_col}))")
  parts.append(f"ORDER BY ({', '.join(dims)})")
  parts.append("SETTINGS index_granularity = 8192")
  return " ".join(parts)


LOG_GENERALIZER_STAT_TABLES = tuple(
  {
    'file_prefix': prefix,
    'table': table,
    'header': header,
    'create_table_query': build_create(table, header, engine, part),
  }
  for prefix, table, header, engine, part in RAW
)

REQUEST_STATS_PROJECTION_QUERY = (
  "ALTER TABLE RequestStatsHourly ADD PROJECTION p_by_cc_tag "
  "(SELECT sdate, colo_id, cc_id, tag_id, country_code, "
  "sum(imp), sum(imp_unverified), sum(clicks), sum(actions), "
  "sum(adv_amount), sum(pub_amount), sum(isp_amount) "
  "GROUP BY sdate, colo_id, cc_id, tag_id, country_code)"
)
