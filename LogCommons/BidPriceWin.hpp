#pragma once

#include <iosfwd>
#include <string>

#include <LogCommons/CsvUtils.hpp>
#include <LogCommons/GenericLogIoImpl.hpp>
#include <LogCommons/LogCommons.hpp>

namespace AdServer::LogProcessing
{
  // Thin OpenRTB win/notice signal for bid-price control
  // (docs/BID_PRICE_SPEC.md §7.1). Join key = creative RequestId.
  struct BidPriceWinData
  {
    SecondsTimestamp time;
    std::string request_id;
    std::string source_id;
    double win_price = 0; // CPM, same units as BidPriceEvent sent/original
    unsigned long engine_version = 0;
  };

  using BidPriceWinCollector = SeqCollector<BidPriceWinData>;

  struct BidPriceWinTraits:
    LogDefaultTraits<BidPriceWinCollector, false, false>
  {
    static const char*
    csv_base_name()
    {
      return "BidPriceWin";
    }

    static const char*
    csv_header()
    {
      return "Timestamp,RequestID,SourceID,WinPrice,EngineVersion";
    }

    static std::ostream&
    write_data_as_csv(
      std::ostream& os,
      const BaseTraits::CollectorType::DataT& data);
  };
}
