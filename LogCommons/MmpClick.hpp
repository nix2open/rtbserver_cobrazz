#pragma once

#include <iosfwd>
#include <string>

#include <LogCommons/CsvUtils.hpp>
#include <LogCommons/GenericLogIoImpl.hpp>
#include <LogCommons/LogCommons.hpp>

namespace AdServer::LogProcessing
{
  // Click id issued into MMP tracker (docs/MMP_POSTBACK_SPEC.md §10.2).
  struct MmpClickData
  {
    SecondsTimestamp click_time;
    std::string click_id;
    std::string request_id;
    std::string cloud_id;
    unsigned long adv_account_id = 0;
    unsigned long campaign_id = 0;
    unsigned long ccg_id = 0;
    unsigned long cc_id = 0;
    unsigned long tag_id = 0;
    unsigned long colo_id = 0;
    std::string source_id;
    std::string uid;
    std::string idfa;
    std::string gaid;
    std::string app_id;
    unsigned long creative_id = 0;
  };

  using MmpClickCollector = SeqCollector<MmpClickData>;

  struct MmpClickTraits:
    LogDefaultTraits<MmpClickCollector, false, false>
  {
    static const char*
    csv_base_name()
    {
      return "MmpClick";
    }

    static const char*
    csv_header()
    {
      return
        "ClickTime,ClickId,RequestId,CloudId,AdvAccountId,CampaignId,CcgId,"
        "CcId,TagId,ColoId,SourceId,Uid,Idfa,Gaid,AppId,CreativeId";
    }

    static std::ostream&
    write_data_as_csv(
      std::ostream& os,
      const BaseTraits::CollectorType::DataT& data);
  };
}
