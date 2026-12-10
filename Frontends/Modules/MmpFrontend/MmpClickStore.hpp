#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#include <LogCommons/MmpClick.hpp>
#include <ReferenceCounting/AtomicImpl.hpp>
#include <ReferenceCounting/SmartPtr.hpp>
#include <Generics/ActiveObject.hpp>
#include <Generics/CompositeActiveObject.hpp>
#include <Generics/Scheduler.hpp>
#include <Generics/TaskRunner.hpp>
#include <Logger/Logger.hpp>
#include <LogCommons/LogHolder.hpp>

namespace AdServer::Mmp
{
  struct ClickRecord
  {
    std::int64_t click_time = 0;
    std::string click_id;
    std::string request_id;
    std::string cloud_id;
    unsigned adv_account_id = 0;
    unsigned campaign_id = 0;
    unsigned ccg_id = 0;
    unsigned cc_id = 0;
    unsigned tag_id = 0;
    unsigned colo_id = 0;
    std::string source_id;
    std::string uid;
    std::string idfa;
    std::string gaid;
    std::string app_id;
    unsigned creative_id = 0;
  };

  // Local click index for postback join + async CSV to CH.
  class ClickStore:
    public Generics::CompositeActiveObject,
    public virtual Generics::RefCountableActiveObject,
    public virtual ReferenceCounting::AtomicImpl
  {
  public:
    ClickStore(
      Generics::ActiveObjectCallback* callback,
      Logging::Logger* logger,
      const std::string& out_dir,
      const std::string& index_dir,
      const Generics::Time& flush_period);

    void
    put(const ClickRecord& record) noexcept;

    bool
    get(const std::string& click_id, ClickRecord& out) const noexcept;

  private:
    using SavePolicy = AdServer::LogProcessing::SimpleCsvSavePolicy<
      AdServer::LogProcessing::MmpClickTraits>;
    using LogHolder = AdServer::LogProcessing::LogHolderSharded<
      AdServer::LogProcessing::MmpClickTraits,
      SavePolicy>;
    using LogHolder_var = ReferenceCounting::SmartPtr<LogHolder>;

    Generics::Time
    flush_logs_() noexcept;

    Logging::Logger_var logger_;
    std::string index_dir_;
    LogHolder_var logger_holder_;
    Generics::Planner_var scheduler_;
    Generics::TaskRunner_var task_runner_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, ClickRecord> memory_;
  };

  using ClickStore_var = ReferenceCounting::SmartPtr<ClickStore>;
}
