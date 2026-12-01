#pragma once

#include <string>
#include <string_view>

#include <Generics/ActiveObject.hpp>
#include <Generics/CompositeActiveObject.hpp>
#include <Generics/Scheduler.hpp>
#include <Generics/TaskRunner.hpp>
#include <Logger/Logger.hpp>
#include <ReferenceCounting/AtomicImpl.hpp>
#include <ReferenceCounting/SmartPtr.hpp>

#include <LogCommons/BidPriceWin.hpp>
#include <LogCommons/LogHolder.hpp>

namespace AdServer::ImprTrack
{
  // Async BidPriceWin CSV writer for OpenRTB notice/impression confirms.
  class BidPriceWinLogger:
    public Generics::CompositeActiveObject,
    public virtual Generics::RefCountableActiveObject,
    public virtual ReferenceCounting::AtomicImpl
  {
  public:
    BidPriceWinLogger(
      Generics::ActiveObjectCallback* callback,
      Logging::Logger* logger,
      const std::string& out_dir,
      const Generics::Time& flush_period);

    void
    process(
      std::string_view request_id,
      std::string_view source_id,
      double win_price_cpm,
      unsigned long engine_version) noexcept;

  private:
    using SavePolicy = AdServer::LogProcessing::SimpleCsvSavePolicy<
      AdServer::LogProcessing::BidPriceWinTraits>;
    using LogHolder = AdServer::LogProcessing::LogHolderSharded<
      AdServer::LogProcessing::BidPriceWinTraits,
      SavePolicy>;
    using LogHolder_var = ReferenceCounting::SmartPtr<LogHolder>;

    Generics::Time
    flush_logs_() noexcept;

    Logging::Logger_var logger_;
    LogHolder_var logger_holder_;
    Generics::Planner_var scheduler_;
    Generics::TaskRunner_var task_runner_;
  };

  using BidPriceWinLogger_var = ReferenceCounting::SmartPtr<BidPriceWinLogger>;
}
