#pragma once

#include <mutex>
#include <unordered_map>

#include <eh/Exception.hpp>
#include <ReferenceCounting/AtomicImpl.hpp>
#include <Generics/CompositeActiveObject.hpp>
#include <Logger/Logger.hpp>
#include <Logger/DistributorLogger.hpp>
#include <Logger/ActiveObjectCallback.hpp>
#include <xsd/Frontends/FeConfig.hpp>
#include <Commons/ExecutorPool.hpp>
#include <Frontends/FrontendCommons/HTTPExceptions.hpp>
#include <Frontends/FrontendCommons/FrontendInterface.hpp>
#include <Frontends/CommonModule/CommonModule.hpp>

#include "MmpClickStore.hpp"
#include "MmpConfig.hpp"
#include "MmpEventLogger.hpp"

namespace AdServer::Mmp
{
  class Frontend:
    private FrontendCommons::HTTPExceptions,
    private Logging::LoggerCallbackHolder,
    public virtual FrontendCommons::CoroFrontendInterface,
    public Generics::CompositeActiveObject,
    public ReferenceCounting::AtomicImpl
  {
  public:
    typedef FrontendCommons::HTTPExceptions::Exception Exception;

    Frontend(
      Configuration* frontend_config,
      Logging::Logger* logger,
      std::shared_ptr<AdServer::Commons::ExecutorPool> request_workers,
      CommonModule* common_module)
      /*throw(eh::Exception)*/;

    virtual bool
    will_handle(const String::SubString& uri) noexcept;

    FrontendCommons::RequestTask
    co_handle_request(FCGI::HttpRequestHolder_var request_holder)
      noexcept override;

    virtual void
    init() /*throw(eh::Exception)*/;

    virtual void
    shutdown() noexcept;

  private:
    typedef Configuration::FeConfig::CommonFeConfiguration_type
      CommonFeConfiguration;
    typedef Configuration::FeConfig::MmpFeConfiguration_type
      MmpFeConfiguration;
    typedef std::unique_ptr<CommonFeConfiguration> CommonConfigPtr;
    typedef std::unique_ptr<MmpFeConfiguration> ConfigPtr;

    virtual ~Frontend() noexcept = default;

    void
    parse_config_() /*throw(Exception)*/;

    FrontendCommons::RequestTask
    process_request_(
      FCGI::HttpRequestHolder_var request_holder,
      FCGI::HttpResponse_var response) noexcept;

    int
    handle_postback_(
      const FCGI::HttpRequest& request,
      FCGI::HttpResponse& response) noexcept;

    int
    handle_click_register_(
      const FCGI::HttpRequest& request,
      FCGI::HttpResponse& response) noexcept;

    bool
    dedup_seen_(const std::string& key) noexcept;

  private:
    Configuration_var frontend_config_;
    CommonConfigPtr common_config_;
    ConfigPtr config_;
    CommonModule_var common_module_;
    std::shared_ptr<AdServer::Commons::ExecutorPool> workers_;
    Config mmp_config_;
    EventLogger_var event_logger_;
    ClickStore_var click_store_;
    std::mutex dedup_mutex_;
    std::unordered_map<std::string, std::int64_t> dedup_;
  };
}
