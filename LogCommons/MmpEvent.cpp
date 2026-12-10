#include "MmpEvent.hpp"

namespace AdServer::LogProcessing
{
  template <> const char*
  MmpEventTraits::B::base_name_ = "MmpEvent";

  template <> const char*
  MmpEventTraits::B::signature_ = "<UNDEFINED>";

  template <> const char*
  MmpEventTraits::B::current_version_ = "<UNDEFINED>";

  namespace
  {
    std::ostream&
    write_opt_string_as_csv(std::ostream& os, const std::string& value)
    {
      if (value.empty())
      {
        os << "\\N";
        return os;
      }
      return write_string_as_csv(os, value);
    }
  }

  std::ostream&
  MmpEventTraits::write_data_as_csv(
    std::ostream& os,
    const BaseTraits::CollectorType::DataT& data)
  {
    write_date_as_csv(os, data.ingest_time) << ',';
    write_date_as_csv(os, data.event_time) << ',';
    write_opt_string_as_csv(os, data.install_time) << ',';
    os << data.mmp_id << ',';
    write_string_as_csv(os, data.cloud_id) << ',';
    write_string_as_csv(os, data.click_id) << ',';
    write_string_as_csv(os, data.event_name) << ',';
    write_string_as_csv(os, data.event_value) << ',';
    write_string_as_csv(os, data.transaction_id) << ',';
    write_string_as_csv(os, data.match_type) << ',';
    write_string_as_csv(os, data.app_id) << ',';
    write_string_as_csv(os, data.app_name) << ',';
    write_string_as_csv(os, data.idfa) << ',';
    write_string_as_csv(os, data.gaid) << ',';
    write_string_as_csv(os, data.oaid) << ',';
    write_string_as_csv(os, data.advertising_id) << ',';
    write_string_as_csv(os, data.ip) << ',';
    write_string_as_csv(os, data.os) << ',';
    write_string_as_csv(os, data.lang) << ',';
    write_string_as_csv(os, data.wifi) << ',';
    write_string_as_csv(os, data.campaign_name) << ',';
    write_string_as_csv(os, data.campaign_id_ext) << ',';
    write_string_as_csv(os, data.site_id_ext) << ',';
    os << data.revenue << ',';
    write_string_as_csv(os, data.currency) << ',';
    os << data.is_impression_based << ',';
    os << data.is_attributed << ',';
    os << data.is_organic << ',';
    os << data.is_retargeting << ',';
    os << data.is_rejected << ',';
    write_string_as_csv(os, data.blocked_reason) << ',';
    write_string_as_csv(os, data.blocked_sub_reason) << ',';
    write_string_as_csv(os, data.blocked_reason_value) << ',';
    write_string_as_csv(os, data.join_status) << ',';
    os << data.is_duplicate << ',';
    write_string_as_csv(os, data.request_id) << ',';
    os << data.cc_id << ',';
    os << data.ccg_id << ',';
    os << data.campaign_id << ',';
    os << data.adv_account_id << ',';
    os << data.tag_id << ',';
    os << data.colo_id << ',';
    write_string_as_csv(os, data.uid) << ',';
    write_opt_string_as_csv(os, data.click_time) << ',';
    os << data.action_id << ',';
    os << data.http_status << ',';
    os << data.connector_version << ',';
    write_string_as_csv(os, data.raw_query);
    return os;
  }
}
