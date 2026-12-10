#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace AdServer::Mmp
{
  struct FieldMapping
  {
    std::vector<std::string> from;
    std::string type = "string"; // string|unix_seconds|decimal|bool01|enum_bool|const
    std::string default_value;
    std::string const_value;
    std::vector<std::string> true_values;
    std::vector<std::string> transform; // lower|upper|strip
  };

  struct ConnectorConfig
  {
    unsigned mmp_id = 0;
    std::string name;
    bool enabled = true;
    unsigned success_http_status = 200;
    bool always_200_after_parse = true;
    unsigned connector_version = 1;
    std::unordered_map<std::string, FieldMapping> mapping;
  };

  struct ActionBridgeEvent
  {
    unsigned action_id = 0;
    bool pass_revenue = false;
  };

  struct CloudConfig
  {
    bool enabled = true;
    unsigned adv_account_id = 0;
    std::string token;
    bool accept_organic = false;
    bool accept_rejected = false;
    bool accept_unattributed = false;
    bool accept_retargeting = true;
    bool allow_ifa_fallback = false;
    unsigned click_ttl_days = 7;
    std::vector<std::string> install_event_names = {"install", "af_install"};
    std::unordered_map<std::string, std::string> event_aliases;
    bool action_bridge_enabled = false;
    std::unordered_map<std::string, ActionBridgeEvent> action_bridge_events;
  };

  struct CanonicalMmpEvent
  {
    unsigned mmp_id = 0;
    std::string cloud_id;
    std::string click_id;
    std::string event_name;
    std::string event_value;
    std::string transaction_id;
    std::string match_type;
    // unix seconds; 0 = unset
    std::int64_t event_time = 0;
    std::int64_t install_time = 0;
    std::string app_id;
    std::string app_name;
    std::string idfa;
    std::string gaid;
    std::string oaid;
    std::string advertising_id;
    std::string ip;
    std::string os;
    std::string lang;
    std::string wifi;
    std::string campaign_name;
    std::string campaign_id_ext;
    std::string site_id_ext;
    double revenue = 0;
    std::string currency;
    unsigned is_impression_based = 0;
    int is_attributed = -1;
    unsigned is_organic = 0;
    unsigned is_retargeting = 0;
    unsigned is_rejected = 0;
    std::string blocked_reason;
    std::string blocked_sub_reason;
    std::string blocked_reason_value;
    std::string join_status = "unmatched";
    unsigned is_duplicate = 0;
    std::string request_id;
    unsigned cc_id = 0;
    unsigned ccg_id = 0;
    unsigned campaign_id = 0;
    unsigned adv_account_id = 0;
    unsigned tag_id = 0;
    unsigned colo_id = 0;
    std::string uid;
    std::int64_t click_time = 0;
    unsigned action_id = 0;
    unsigned http_status = 200;
    unsigned connector_version = 1;
    std::string raw_query;
  };

  using ParamMap = std::unordered_map<std::string, std::string>;
}
