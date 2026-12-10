#include "MmpClick.hpp"

namespace AdServer::LogProcessing
{
  template <> const char*
  MmpClickTraits::B::base_name_ = "MmpClick";

  template <> const char*
  MmpClickTraits::B::signature_ = "<UNDEFINED>";

  template <> const char*
  MmpClickTraits::B::current_version_ = "<UNDEFINED>";

  std::ostream&
  MmpClickTraits::write_data_as_csv(
    std::ostream& os,
    const BaseTraits::CollectorType::DataT& data)
  {
    write_date_as_csv(os, data.click_time) << ',';
    write_string_as_csv(os, data.click_id) << ',';
    write_string_as_csv(os, data.request_id) << ',';
    write_string_as_csv(os, data.cloud_id) << ',';
    os << data.adv_account_id << ',';
    os << data.campaign_id << ',';
    os << data.ccg_id << ',';
    os << data.cc_id << ',';
    os << data.tag_id << ',';
    os << data.colo_id << ',';
    write_string_as_csv(os, data.source_id) << ',';
    write_string_as_csv(os, data.uid) << ',';
    write_string_as_csv(os, data.idfa) << ',';
    write_string_as_csv(os, data.gaid) << ',';
    write_string_as_csv(os, data.app_id) << ',';
    os << data.creative_id;
    return os;
  }
}
