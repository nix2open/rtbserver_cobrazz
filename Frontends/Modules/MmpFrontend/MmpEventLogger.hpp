#pragma once

#include <string>

#include <Generics/ActiveObject.hpp>
#include <Generics/CompositeActiveObject.hpp>
#include <Generics/Scheduler.hpp>
#include <Generics/TaskRunner.hpp>
#include <Logger/Logger.hpp>
#include <ReferenceCounting/AtomicImpl.hpp>
#include <ReferenceCounting/SmartPtr.hpp>

#include <LogCommons/LogHolder.hpp>
#include <LogCommons/MmpEvent.hpp>

#include "CanonicalMmpEvent.hpp"

namespace AdServer::Mmp
{
  class EventLogger:
    public Generics::CompositeActiveObject,
    public virtual Generics::RefCountableActiveObject,
    public virtual ReferenceCounting::AtomicImpl
  {
  public:
    EventLogger(
      Generics::ActiveObjectCallback* callback,
      Logging::Logger* logger,
      const std::string& out_dir,
      const Generics::Time& flush_period);

    void
    process(const CanonicalMmpEvent& event) noexcept;

  private:
    using SavePolicy = AdServer::LogProcessing::SimpleCsvSavePolicy<
      AdServer::LogProcessing::MmpEventTraits>;
    using LogHolder = AdServer::LogProcessing::LogHolderSharded<
      AdServer::LogProcessing::MmpEventTraits,
      SavePolicy>;
    using LogHolder_var = ReferenceCounting::SmartPtr<LogHolder>;

    Generics::Time
    flush_logs_() noexcept;

    Logging::Logger_var logger_;
    LogHolder_var logger_holder_;
    Generics::Planner_var scheduler_;
    Generics::TaskRunner_var task_runner_;
  };

  using EventLogger_var = ReferenceCounting::SmartPtr<EventLogger>;
}
