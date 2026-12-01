#include "BidPriceWinLogger.hpp"

#include <functional>

#include <sys/stat.h>

#include <Commons/DelegateTaskGoal.hpp>
#include <Generics/Time.hpp>
#include <Stream/MemoryStream.hpp>

namespace AdServer::ImprTrack
{
  namespace
  {
    const char ASPECT[] = "BidPriceWinLogger";
    const Generics::Time RESCHEDULE_AFTER_ERROR(10);
    const char DISABLE_FILE[] = "/opt/foros/server/var/run/bid_price_win.disable";

    bool
    file_exists_(const char* path) noexcept
    {
      struct stat st;
      return ::stat(path, &st) == 0;
    }

    void
    mkdir_p_(const std::string& path) noexcept
    {
      if (path.empty() || file_exists_(path.c_str()))
      {
        return;
      }

      std::string cur;
      cur.reserve(path.size());
      for (std::size_t i = 0; i < path.size(); ++i)
      {
        cur.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size())
        {
          if (cur.size() > 1 && !file_exists_(cur.c_str()))
          {
            ::mkdir(cur.c_str(), 0755);
          }
        }
      }
    }
  }

  BidPriceWinLogger::BidPriceWinLogger(
    Generics::ActiveObjectCallback* callback,
    Logging::Logger* logger,
    const std::string& out_dir,
    const Generics::Time& flush_period)
    : logger_(ReferenceCounting::add_ref(logger)),
      scheduler_(new Generics::Planner(callback)),
      task_runner_(new Generics::TaskRunner(callback, 1))
  {
    mkdir_p_(out_dir);
    logger_holder_ = new LogHolder(
      AdServer::LogProcessing::LogFlushTraits(flush_period, out_dir.c_str()),
      SavePolicy(),
      1);

    add_child_object(scheduler_.in());
    add_child_object(task_runner_.in());

    Commons::make_repeating_task(
      std::bind(&BidPriceWinLogger::flush_logs_, this),
      task_runner_,
      scheduler_)->schedule(flush_period);
  }

  void
  BidPriceWinLogger::process(
    std::string_view request_id,
    std::string_view source_id,
    double win_price_cpm,
    unsigned long engine_version) noexcept
  {
    if (request_id.empty() || file_exists_(DISABLE_FILE))
    {
      return;
    }

    try
    {
      AdServer::LogProcessing::BidPriceWinData data;
      data.time = Generics::Time::get_time_of_day();
      data.request_id.assign(request_id.data(), request_id.size());
      data.source_id.assign(source_id.data(), source_id.size());
      data.win_price = win_price_cpm;
      data.engine_version = engine_version;
      logger_holder_->add_record(std::move(data));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_)
      {
        Stream::Error ostr;
        ostr << "BidPriceWinLogger::process(): eh::Exception caught: " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
    }
  }

  Generics::Time
  BidPriceWinLogger::flush_logs_() noexcept
  {
    try
    {
      return logger_holder_->flush_if_required(Generics::Time::get_time_of_day());
    }
    catch (const eh::Exception& ex)
    {
      if (logger_)
      {
        Stream::Error ostr;
        ostr << "BidPriceWinLogger::flush_logs_(): eh::Exception caught: " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
      return Generics::Time::get_time_of_day() + RESCHEDULE_AFTER_ERROR;
    }
  }
}
