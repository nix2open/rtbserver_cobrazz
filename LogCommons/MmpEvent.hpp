#pragma once

#include <iosfwd>
#include <string>

#include <LogCommons/CsvUtils.hpp>
#include <LogCommons/GenericLogIoImpl.hpp>
#include <LogCommons/LogCommons.hpp>

namespace AdServer::LogProcessing
{
  // MMP S2S postback row (docs/MMP_POSTBACK_SPEC.md §4 / §10.3).
  struct MmpEventData
  {
    SecondsTimestamp ingest_time;
    SecondsTimestamp event_time;
    // empty → written as \\N
    std::string install_time;
    unsigned long mmp_id = 0;
    std::string cloud_id;
    std::string click_id;
    std::string event_name;
    std::string event_value;
    std::string transaction_id;
    std::string match_type;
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
    unsigned long is_impression_based = 0;
    long is_attributed = -1;
    unsigned long is_organic = 0;
    unsigned long is_retargeting = 0;
    unsigned long is_rejected = 0;
    std::string blocked_reason;
    std::string blocked_sub_reason;
    std::string blocked_reason_value;
    std::string join_status;
    unsigned long is_duplicate = 0;
    std::string request_id;
    unsigned long cc_id = 0;
    unsigned long ccg_id = 0;
    unsigned long campaign_id = 0;
    unsigned long adv_account_id = 0;
    unsigned long tag_id = 0;
    unsigned long colo_id = 0;
    std::string uid;
    std::string click_time;
    unsigned long action_id = 0;
    unsigned long http_status = 200;
    unsigned long connector_version = 1;
    std::string raw_query;
  };

  using MmpEventCollector = SeqCollector<MmpEventData>;

  struct MmpEventTraits:
    LogDefaultTraits<MmpEventCollector, false, false>
  {
    static const char*
    csv_base_name()
    {
      return "MmpEvent";
    }

    static const char*
    csv_header()
    {
      return
        "IngestTime,EventTime,InstallTime,MmpId,CloudId,ClickId,EventName,"
        "EventValue,TransactionId,MatchType,AppId,AppName,Idfa,Gaid,Oaid,"
        "AdvertisingId,Ip,Os,Lang,Wifi,CampaignName,CampaignIdExt,SiteIdExt,"
        "Revenue,Currency,IsImpressionBased,IsAttributed,IsOrganic,"
        "IsRetargeting,IsRejected,BlockedReason,BlockedSubReason,"
        "BlockedReasonValue,JoinStatus,IsDuplicate,RequestId,CcId,CcgId,"
        "CampaignId,AdvAccountId,TagId,ColoId,Uid,ClickTime,ActionId,"
        "HttpStatus,ConnectorVersion,RawQuery";
    }

    static std::ostream&
    write_data_as_csv(
      std::ostream& os,
      const BaseTraits::CollectorType::DataT& data);
  };
}
