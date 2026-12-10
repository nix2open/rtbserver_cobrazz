#include "MmpClickStore.hpp"

#include <functional>
#include <sys/stat.h>

#include <Commons/DelegateTaskGoal.hpp>
#include <Frontends/FrontendCommons/MmpClickIndex.hpp>
#include <Generics/Time.hpp>
#include <Stream/MemoryStream.hpp>

namespace AdServer::Mmp
{
  namespace
  {
    const char ASPECT[] = "MmpClickStore";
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

  }

  ClickStore::ClickStore(
    Generics::ActiveObjectCallback* callback,
    Logging::Logger* logger,
    const std::string& out_dir,
    const std::string& index_dir,
    const Generics::Time& flush_period)
    : logger_(ReferenceCounting::add_ref(logger)),
      index_dir_(index_dir),
      scheduler_(new Generics::Planner(callback)),
      task_runner_(new Generics::TaskRunner(callback, 1))
  {
    mkdir_p_(out_dir);
    mkdir_p_(index_dir_);
    logger_holder_ = new LogHolder(
      AdServer::LogProcessing::LogFlushTraits(flush_period, out_dir.c_str()),
      SavePolicy(),
      1);

    add_child_object(scheduler_.in());
    add_child_object(task_runner_.in());

    Commons::make_repeating_task(
      std::bind(&ClickStore::flush_logs_, this),
      task_runner_,
      scheduler_)->schedule(flush_period);
  }

  void
  ClickStore::put(const ClickRecord& record) noexcept
  {
    if (record.click_id.empty())
    {
      return;
    }

    try
    {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        memory_[record.click_id] = record;
      }
      FrontendCommons::MmpClickIndexRecord idx;
      idx.click_time = record.click_time;
      idx.click_id = record.click_id;
      idx.request_id = record.request_id;
      idx.cloud_id = record.cloud_id;
      idx.adv_account_id = record.adv_account_id;
      idx.campaign_id = record.campaign_id;
      idx.ccg_id = record.ccg_id;
      idx.cc_id = record.cc_id;
      idx.tag_id = record.tag_id;
      idx.colo_id = record.colo_id;
      idx.source_id = record.source_id;
      idx.uid = record.uid;
      idx.idfa = record.idfa;
      idx.gaid = record.gaid;
      idx.app_id = record.app_id;
      idx.creative_id = record.creative_id;
      FrontendCommons::mmp_click_index_put(index_dir_, idx);

      AdServer::LogProcessing::MmpClickData data;
      data.click_time = Generics::Time(
        record.click_time > 0 ? record.click_time :
          static_cast<std::int64_t>(Generics::Time::get_time_of_day().tv_sec));
      data.click_id = record.click_id;
      data.request_id = record.request_id;
      data.cloud_id = record.cloud_id;
      data.adv_account_id = record.adv_account_id;
      data.campaign_id = record.campaign_id;
      data.ccg_id = record.ccg_id;
      data.cc_id = record.cc_id;
      data.tag_id = record.tag_id;
      data.colo_id = record.colo_id;
      data.source_id = record.source_id;
      data.uid = record.uid;
      data.idfa = record.idfa;
      data.gaid = record.gaid;
      data.app_id = record.app_id;
      data.creative_id = record.creative_id;
      logger_holder_->add_record(std::move(data));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_)
      {
        Stream::Error ostr;
        ostr << "Mmp::ClickStore::put(): " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
    }
  }

  bool
  ClickStore::get(const std::string& click_id, ClickRecord& out) const noexcept
  {
    if (click_id.empty())
    {
      return false;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = memory_.find(click_id);
      if (it != memory_.end())
      {
        out = it->second;
        return true;
      }
    }
    FrontendCommons::MmpClickIndexRecord idx;
    if (!FrontendCommons::mmp_click_index_get(index_dir_, click_id, idx))
    {
      return false;
    }
    out.click_time = idx.click_time;
    out.click_id = idx.click_id;
    out.request_id = idx.request_id;
    out.cloud_id = idx.cloud_id;
    out.adv_account_id = idx.adv_account_id;
    out.campaign_id = idx.campaign_id;
    out.ccg_id = idx.ccg_id;
    out.cc_id = idx.cc_id;
    out.tag_id = idx.tag_id;
    out.colo_id = idx.colo_id;
    out.source_id = idx.source_id;
    out.uid = idx.uid;
    out.idfa = idx.idfa;
    out.gaid = idx.gaid;
    out.app_id = idx.app_id;
    out.creative_id = idx.creative_id;
    return true;
  }

  Generics::Time
  ClickStore::flush_logs_() noexcept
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
        ostr << "Mmp::ClickStore::flush_logs_(): " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
      return Generics::Time::get_time_of_day() + RESCHEDULE_AFTER_ERROR;
    }
  }
}
