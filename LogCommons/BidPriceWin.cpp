#include "BidPriceWin.hpp"

namespace AdServer::LogProcessing
{
  template <> const char*
  BidPriceWinTraits::B::base_name_ = "BidPriceWin";

  template <> const char*
  BidPriceWinTraits::B::signature_ = "<UNDEFINED>";

  template <> const char*
  BidPriceWinTraits::B::current_version_ = "<UNDEFINED>";

  std::ostream&
  BidPriceWinTraits::write_data_as_csv(
    std::ostream& os,
    const BaseTraits::CollectorType::DataT& data)
  {
    write_date_as_csv(os, data.time) << ',';
    write_string_as_csv(os, data.request_id) << ',';
    write_string_as_csv(os, data.source_id) << ',';
    os << data.win_price << ',';
    os << data.engine_version;
    return os;
  }
}
