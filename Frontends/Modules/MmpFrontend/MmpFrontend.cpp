#include "MmpFrontend.hpp"

#include <cstdlib>
#include <ctime>

#include <Commons/ErrorHandler.hpp>
#include <Frontends/FrontendCommons/HTTPUtils.hpp>
#include <Generics/Time.hpp>
#include <Logger/StreamLogger.hpp>
#include <Stream/MemoryStream.hpp>

#include "MmpMapper.hpp"
#include "RequestInfoFiller.hpp"

namespace AdServer::Mmp
{
  namespace
  {
    namespace Aspect
    {
      const char MMP_FRONTEND[] = "MmpFrontend";
    }

    const char POSTBACK_URI[] = "/api/verificator/mmp";
    const char CLICK_URI[] = "/api/verificator/mmp/click";
    const char DEFAULT_OUT[] = "/opt/foros/server/var/log/FCGIMmpServer/Out";
    const char DEFAULT_INDEX[] = "/opt/foros/server/var/run/mmp_clicks";
  }

  Frontend::Frontend(
    Configuration* frontend_config,
    Logging::Logger* logger,
    std::shared_ptr<AdServer::Commons::ExecutorPool> request_workers,
    CommonModule* common_module)
    /*throw(eh::Exception)*/
    : Logging::LoggerCallbackHolder(
        Logging::Logger_var(
          new Logging::SeveritySelectorLogger(
            logger,
            0,
            frontend_config->get().MmpFeConfiguration().present() ?
              frontend_config->get().MmpFeConfiguration()->Logger().log_level() :
              Logging::Logger::INFO)),
        "Mmp::Frontend",
        Aspect::MMP_FRONTEND,
        0),
      frontend_config_(ReferenceCounting::add_ref(frontend_config)),
      common_module_(ReferenceCounting::add_ref(common_module)),
      workers_(std::move(request_workers))
  {}

  void
  Frontend::parse_config_() /*throw(Exception)*/
  {
    ::Config::ErrorHandler error_handler;
    const auto& fe_config = frontend_config_->get();

    if (!fe_config.CommonFeConfiguration().present())
    {
      throw Exception("CommonFeConfiguration isn't present");
    }
    common_config_ =
      CommonConfigPtr(new CommonFeConfiguration(*fe_config.CommonFeConfiguration()));

    if (!fe_config.MmpFeConfiguration().present())
    {
      throw Exception("MmpFeConfiguration isn't present");
    }
    config_ = ConfigPtr(new MmpFeConfiguration(*fe_config.MmpFeConfiguration()));
  }

  bool
  Frontend::will_handle(const String::SubString& uri) noexcept
  {
    std::string found_uri;
    if (config_ && FrontendCommons::find_uri(config_->UriList().Uri(), uri, found_uri))
    {
      return true;
    }
    return uri == String::SubString(POSTBACK_URI) ||
      uri == String::SubString(CLICK_URI) ||
      (uri.size() >= sizeof(POSTBACK_URI) - 1 &&
        uri.compare(0, sizeof(POSTBACK_URI) - 1, POSTBACK_URI) == 0);
  }

  void
  Frontend::init() /*throw(eh::Exception)*/
  {
    parse_config_();

    const std::string out_dir = DEFAULT_OUT;
    const std::string index_dir = DEFAULT_INDEX;
    const Generics::Time flush(5);

    event_logger_ = new EventLogger(callback(), logger(), out_dir + "/MmpEvent", flush);
    click_store_ = new ClickStore(
      callback(),
      logger(),
      out_dir + "/MmpClick",
      index_dir,
      flush);

    add_child_object(event_logger_.in());
    add_child_object(click_store_.in());
    activate_object();
  }

  void
  Frontend::shutdown() noexcept
  {
    try
    {
      deactivate_object();
      wait_object();
    }
    catch (...)
    {
    }
  }

  FrontendCommons::RequestTask
  Frontend::co_handle_request(FCGI::HttpRequestHolder_var request_holder)
    noexcept
  {
    co_await AdServer::Commons::ExecutorPool::yield(workers_);
    FCGI::HttpResponse_var response_ptr(new FCGI::HttpResponse());
    auto result = co_await process_request_(std::move(request_holder), std::move(response_ptr));
    co_return std::move(result);
  }

  bool
  Frontend::dedup_seen_(const std::string& key) noexcept
  {
    const std::int64_t now = static_cast<std::int64_t>(::time(nullptr));
    const std::int64_t ttl = 7 * 24 * 3600;
    std::lock_guard<std::mutex> lock(dedup_mutex_);
    for (auto it = dedup_.begin(); it != dedup_.end();)
    {
      if (now - it->second > ttl)
      {
        it = dedup_.erase(it);
      }
      else
      {
        ++it;
      }
    }
    if (dedup_.find(key) != dedup_.end())
    {
      return true;
    }
    dedup_[key] = now;
    return false;
  }

  int
  Frontend::handle_click_register_(
    const FCGI::HttpRequest& request,
    FCGI::HttpResponse& response) noexcept
  {
    ParamMap params;
    RequestInfoFiller::fill(params, request);

    ClickRecord rec;
    rec.click_id = params["click_id"];
    if (rec.click_id.empty())
    {
      rec.click_id = params["request_id"];
    }
    rec.request_id = params["request_id"];
    rec.cloud_id = params["cloud_id"];
    rec.source_id = params["source_id"];
    rec.uid = params["uid"];
    rec.idfa = params["idfa"];
    rec.gaid = params["gaid"];
    rec.app_id = params["app_id"];
    rec.click_time = static_cast<std::int64_t>(::time(nullptr));
    rec.adv_account_id =
      static_cast<unsigned>(std::strtoul(params["adv_account_id"].c_str(), nullptr, 10));
    rec.campaign_id =
      static_cast<unsigned>(std::strtoul(params["campaign_id"].c_str(), nullptr, 10));
    rec.ccg_id =
      static_cast<unsigned>(std::strtoul(params["ccg_id"].c_str(), nullptr, 10));
    rec.cc_id =
      static_cast<unsigned>(std::strtoul(params["cc_id"].c_str(), nullptr, 10));
    rec.tag_id =
      static_cast<unsigned>(std::strtoul(params["tag_id"].c_str(), nullptr, 10));
    rec.colo_id =
      static_cast<unsigned>(std::strtoul(params["colo_id"].c_str(), nullptr, 10));
    rec.creative_id =
      static_cast<unsigned>(std::strtoul(params["creative_id"].c_str(), nullptr, 10));

    if (rec.click_id.empty())
    {
      response.set_status(400);
      return 400;
    }

    if (click_store_)
    {
      click_store_->put(rec);
    }
    response.set_status(200);
    return 200;
  }

  int
  Frontend::handle_postback_(
    const FCGI::HttpRequest& request,
    FCGI::HttpResponse& response) noexcept
  {
    mmp_config_.reload_if_needed();

    ParamMap params;
    RequestInfoFiller::fill(params, request);

    const std::string mmp_id_s = params["mmp_id"];
    const std::string cloud_id = params["cloud_id"];
    if (mmp_id_s.empty() || cloud_id.empty())
    {
      response.set_status(400);
      return 400;
    }

    const unsigned mmp_id =
      static_cast<unsigned>(std::strtoul(mmp_id_s.c_str(), nullptr, 10));
    auto connector = mmp_config_.connector(mmp_id);
    if (!connector || !connector->enabled)
    {
      response.set_status(400);
      return 400;
    }

    auto cloud = mmp_config_.cloud(cloud_id);
    // Unknown cloud: accept but mark unmatched/filtered path still logs.
    CloudConfig default_cloud;
    const CloudConfig* cloud_ptr = cloud ? cloud.get() : &default_cloud;
    if (cloud && !cloud->enabled)
    {
      response.set_status(403);
      return 403;
    }
    if (cloud && !cloud->token.empty())
    {
      const std::string token = params["token"];
      if (token != cloud->token)
      {
        response.set_status(403);
        return 403;
      }
    }

    CanonicalMmpEvent event = Mapper::map_event(params, *connector, cloud_ptr);
    event.raw_query = RequestInfoFiller::raw_query(request);
    event.http_status = connector->success_http_status;

    bool filtered = false;
    if (event.is_rejected && cloud_ptr && !cloud_ptr->accept_rejected)
    {
      filtered = true;
    }
    if (event.is_organic && cloud_ptr && !cloud_ptr->accept_organic)
    {
      filtered = true;
    }
    if (event.is_attributed == 0 && cloud_ptr && !cloud_ptr->accept_unattributed)
    {
      filtered = true;
    }
    if (event.is_retargeting && cloud_ptr && !cloud_ptr->accept_retargeting)
    {
      filtered = true;
    }

    if (filtered)
    {
      event.join_status = "filtered";
    }
    else if (dedup_seen_(Mapper::dedup_key(event)))
    {
      event.is_duplicate = 1;
      event.join_status = "duplicate";
    }
    else if (!event.click_id.empty() && click_store_)
    {
      ClickRecord click;
      if (click_store_->get(event.click_id, click))
      {
        const std::int64_t now = static_cast<std::int64_t>(::time(nullptr));
        const unsigned ttl_days = cloud_ptr ? cloud_ptr->click_ttl_days : 7;
        if (click.click_time > 0 &&
          now - click.click_time > static_cast<std::int64_t>(ttl_days) * 86400)
        {
          event.join_status = "expired";
        }
        else
        {
          event.join_status = "matched";
          event.request_id = click.request_id;
          event.cc_id = click.cc_id;
          event.ccg_id = click.ccg_id;
          event.campaign_id = click.campaign_id;
          event.adv_account_id =
            click.adv_account_id ? click.adv_account_id : event.adv_account_id;
          event.tag_id = click.tag_id;
          event.colo_id = click.colo_id;
          event.uid = click.uid;
          event.click_time = click.click_time;
          if (event.app_id.empty())
          {
            event.app_id = click.app_id;
          }
        }
      }
      else
      {
        event.join_status = "unmatched";
      }
    }
    else
    {
      event.join_status = "unmatched";
    }

    if (event_logger_)
    {
      event_logger_->process(event);
    }

    response.set_status(static_cast<int>(event.http_status));
    return static_cast<int>(event.http_status);
  }

  FrontendCommons::RequestTask
  Frontend::process_request_(
    FCGI::HttpRequestHolder_var request_holder,
    FCGI::HttpResponse_var response) noexcept
  {
    const FCGI::HttpRequest& request = request_holder->request();
    int http_result = 200;

    try
    {
      const String::SubString uri = request.uri();
      if (uri == String::SubString(CLICK_URI) ||
        (uri.size() >= sizeof(CLICK_URI) - 1 &&
          uri.compare(0, sizeof(CLICK_URI) - 1, CLICK_URI) == 0))
      {
        http_result = handle_click_register_(request, *response);
      }
      else
      {
        http_result = handle_postback_(request, *response);
      }
    }
    catch (const eh::Exception& ex)
    {
      Stream::Error ostr;
      ostr << "Mmp::Frontend::process_request_(): " << ex.what();
      logger()->log(ostr.str(), Logging::Logger::ERROR, Aspect::MMP_FRONTEND);
      http_result = 500;
      response->set_status(500);
    }

    co_return FrontendCommons::RequestResult{http_result, response, false};
  }
}
