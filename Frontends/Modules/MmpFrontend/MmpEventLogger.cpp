#include "MmpEventLogger.hpp"

#include <functional>
#include <sys/stat.h>

#include <Commons/DelegateTaskGoal.hpp>
#include <Generics/Time.hpp>
#include <Stream/MemoryStream.hpp>

namespace AdServer::Mmp
{
  namespace
  {
    const char ASPECT[] = "MmpEventLogger";
    const Generics::Time RESCHEDULE_AFTER_ERROR(10);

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

    std::string
    format_ts(std::int64_t unix_sec)
    {
      if (unix_sec <= 0)
      {
        return {};
      }
      const Generics::Time t(unix_sec);
      return t.get_gm_time().format("%Y-%m-%d %H:%M:%S");
    }
  }

  EventLogger::EventLogger(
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
      std::bind(&EventLogger::flush_logs_, this),
      task_runner_,
      scheduler_)->schedule(flush_period);
  }

  void
  EventLogger::process(const CanonicalMmpEvent& event) noexcept
  {
    try
    {
      AdServer::LogProcessing::MmpEventData data;
      const Generics::Time now = Generics::Time::get_time_of_day();
      data.ingest_time = now;
      data.event_time = Generics::Time(
        event.event_time > 0 ? event.event_time :
          static_cast<std::int64_t>(now.tv_sec));
      data.install_time = format_ts(event.install_time);
      data.mmp_id = event.mmp_id;
      data.cloud_id = event.cloud_id;
      data.click_id = event.click_id;
      data.event_name = event.event_name;
      data.event_value = event.event_value;
      data.transaction_id = event.transaction_id;
      data.match_type = event.match_type;
      data.app_id = event.app_id;
      data.app_name = event.app_name;
      data.idfa = event.idfa;
      data.gaid = event.gaid;
      data.oaid = event.oaid;
      data.advertising_id = event.advertising_id;
      data.ip = event.ip;
      data.os = event.os;
      data.lang = event.lang;
      data.wifi = event.wifi;
      data.campaign_name = event.campaign_name;
      data.campaign_id_ext = event.campaign_id_ext;
      data.site_id_ext = event.site_id_ext;
      data.revenue = event.revenue;
      data.currency = event.currency;
      data.is_impression_based = event.is_impression_based;
      data.is_attributed = event.is_attributed;
      data.is_organic = event.is_organic;
      data.is_retargeting = event.is_retargeting;
      data.is_rejected = event.is_rejected;
      data.blocked_reason = event.blocked_reason;
      data.blocked_sub_reason = event.blocked_sub_reason;
      data.blocked_reason_value = event.blocked_reason_value;
      data.join_status = event.join_status;
      data.is_duplicate = event.is_duplicate;
      data.request_id = event.request_id;
      data.cc_id = event.cc_id;
      data.ccg_id = event.ccg_id;
      data.campaign_id = event.campaign_id;
      data.adv_account_id = event.adv_account_id;
      data.tag_id = event.tag_id;
      data.colo_id = event.colo_id;
      data.uid = event.uid;
      data.click_time = format_ts(event.click_time);
      data.action_id = event.action_id;
      data.http_status = event.http_status;
      data.connector_version = event.connector_version;
      data.raw_query = event.raw_query;
      logger_holder_->add_record(std::move(data));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_)
      {
        Stream::Error ostr;
        ostr << "Mmp::EventLogger::process(): " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
    }
  }

  Generics::Time
  EventLogger::flush_logs_() noexcept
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
        ostr << "Mmp::EventLogger::flush_logs_(): " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
      return Generics::Time::get_time_of_day() + RESCHEDULE_AFTER_ERROR;
    }
  }
}
