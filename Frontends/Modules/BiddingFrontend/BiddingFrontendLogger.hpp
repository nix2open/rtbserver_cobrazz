#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include <Generics/ActiveObject.hpp>
#include <Generics/CompositeActiveObject.hpp>
#include <Generics/MonoAllocator.hpp>
#include <Generics/Scheduler.hpp>
#include <Generics/TaskRunner.hpp>
#include <Logger/Logger.hpp>
#include <ReferenceCounting/AtomicImpl.hpp>
#include <ReferenceCounting/SmartPtr.hpp>

#include <CampaignSvcs/CampaignCommons/CampaignTypes.hpp>
#include <LogCommons/BidPriceEvent.hpp>
#include <LogCommons/GeoLogger.hpp>
#include <LogCommons/InventorySample.hpp>
#include <LogCommons/LogHolder.hpp>

#include "BidPrice.hpp"
#include "SrcQps.hpp"

namespace AdServer::Bidding
{
  class BiddingFrontendLogger:
    public Generics::CompositeActiveObject,
    public virtual Generics::RefCountableActiveObject,
    public virtual ReferenceCounting::AtomicImpl
  {
  public:
    DECLARE_EXCEPTION(Exception, eh::DescriptiveException);

    struct GeoParams
    {
      GeoParams();

      GeoParams(const GeoParams&) = delete;
      GeoParams& operator=(const GeoParams&) = delete;
      GeoParams(GeoParams&&) = delete;
      GeoParams& operator=(GeoParams&&) = delete;

      static constexpr std::size_t ARENA_SIZE = 512;

      Generics::MonoAllocatorFixedArena<ARENA_SIZE> arena;
      Generics::MonoString ip;
      Generics::MonoString source;
      AdServer::CampaignSvcs::CoordDecimal lat = AdServer::CampaignSvcs::CoordDecimal::ZERO;
      AdServer::CampaignSvcs::CoordDecimal lon = AdServer::CampaignSvcs::CoordDecimal::ZERO;
      Generics::MonoString type;
      Generics::MonoString country;
      Generics::MonoString region;
      Generics::MonoString city;
    };

    struct InventorySampleParams
    {
      InventorySampleParams();

      InventorySampleParams(const InventorySampleParams&) = delete;
      InventorySampleParams& operator=(const InventorySampleParams&) = delete;
      InventorySampleParams(InventorySampleParams&&) = delete;
      InventorySampleParams& operator=(InventorySampleParams&&) = delete;

      static constexpr std::size_t ARENA_SIZE = 2048;

      Generics::MonoAllocatorFixedArena<ARENA_SIZE> arena;
      Generics::MonoString request_id;
      Generics::MonoString ssp_id;
      Generics::MonoString inventory_type;
      Generics::MonoString country;
      Generics::MonoString region;
      Generics::MonoString device_type;
      Generics::MonoString os;
      Generics::MonoString ad_format;
      Generics::MonoString size;
      Generics::MonoString publisher_id;
      Generics::MonoString domain;
      Generics::MonoString app_bundle;
      Generics::MonoString tag_id;
      Generics::MonoString deal_id;
      Generics::MonoString bidfloor_cur;
      Generics::MonoString make;
      Generics::MonoString model;
      Generics::MonoString os_version;
      Generics::MonoString carrier;
      Generics::MonoString language;
      Generics::MonoString connection_type;
      Generics::MonoString api;
      Generics::MonoString auction_type;
      Generics::MonoString private_auction;
      Generics::MonoString instl;
      Generics::MonoString rewarded;
      Generics::MonoString skippable;
      Generics::MonoString video_placement;
      Generics::MonoString secure;
      Generics::MonoString has_device_id;
      unsigned long user_known = 0;
      double bidfloor = 0;
      unsigned long long uid_hash = 0;
    };

    struct BidPriceEventParams
    {
      BidPriceEventParams();

      BidPriceEventParams(const BidPriceEventParams&) = delete;
      BidPriceEventParams& operator=(const BidPriceEventParams&) = delete;
      BidPriceEventParams(BidPriceEventParams&&) = delete;
      BidPriceEventParams& operator=(BidPriceEventParams&&) = delete;

      static constexpr std::size_t ARENA_SIZE = 1024;

      Generics::MonoAllocatorFixedArena<ARENA_SIZE> arena;
      Generics::MonoString request_id;
      Generics::MonoString source_id;
      Generics::MonoString tag_id;
      Generics::MonoString size;
      Generics::MonoString format;
      Generics::MonoString country;
      Generics::MonoString device_type;
      Generics::MonoString mode;
      Generics::MonoString bucket;
      Generics::MonoString reason;
      long at = -1;
      double bidfloor = 0;
      double pub_payout_price = 0; // before cost_coef
      double original_price = 0; // after cost_coef, before BidPrice
      double model_price = 0;
      bool has_model_price = false;
      double sent_price = 0; // after BidPrice
      unsigned long percent = 0;
      unsigned long engine_version = 0;
    };

    BiddingFrontendLogger(
      Generics::ActiveObjectCallback* callback,
      Logging::Logger* logger,
      const std::string& log_root,
      const Generics::Time& geo_period,
      unsigned long geo_shards,
      float inventory_sample_rate = 0.02f);

    void
    process_geo(GeoParams&& params) noexcept;

    // Hot-path gate: no file I/O. Call before building InventorySampleParams.
    bool
    should_keep_inventory_sample(std::string_view request_id) const noexcept;

    void
    process_inventory_sample(InventorySampleParams&& params) noexcept;

    void
    process_bid_price_event(BidPriceEventParams&& params) noexcept;

    BidPrice::Controller&
    bid_price() noexcept
    {
      return bid_price_;
    }

    SrcQps::Controller&
    src_qps() noexcept
    {
      return src_qps_;
    }

  protected:
    virtual
    ~BiddingFrontendLogger() noexcept = default;

  private:
    using GeoSavePolicy = AdServer::LogProcessing::SimpleCsvSavePolicy<
      AdServer::LogProcessing::GeoLoggerTraits>;
    using GeoLogHolder = AdServer::LogProcessing::LogHolderSharded<
      AdServer::LogProcessing::GeoLoggerTraits,
      GeoSavePolicy>;
    using GeoLogHolder_var = ReferenceCounting::SmartPtr<GeoLogHolder>;

    using InventorySavePolicy = AdServer::LogProcessing::SimpleCsvSavePolicy<
      AdServer::LogProcessing::InventorySampleTraits>;
    using InventoryLogHolder = AdServer::LogProcessing::LogHolderSharded<
      AdServer::LogProcessing::InventorySampleTraits,
      InventorySavePolicy>;
    using InventoryLogHolder_var = ReferenceCounting::SmartPtr<InventoryLogHolder>;

    using BidPriceSavePolicy = AdServer::LogProcessing::SimpleCsvSavePolicy<
      AdServer::LogProcessing::BidPriceEventTraits>;
    using BidPriceLogHolder = AdServer::LogProcessing::LogHolderSharded<
      AdServer::LogProcessing::BidPriceEventTraits,
      BidPriceSavePolicy>;
    using BidPriceLogHolder_var = ReferenceCounting::SmartPtr<BidPriceLogHolder>;

    Generics::Time
    flush_logs_() noexcept;

    void
    reload_inventory_controls_() noexcept;

    bool
    should_log_inventory_issue_() noexcept;

    static bool
    keep_sample_(const std::string_view request_id, float sample_rate) noexcept;

    static float
    clamp_sample_rate_(float rate, bool allow_high) noexcept;

  private:
    Logging::Logger_var logger_;
    GeoLogHolder_var geo_logger_;
    InventoryLogHolder_var inventory_logger_;
    BidPriceLogHolder_var bid_price_logger_;
    BidPrice::Controller bid_price_;
    SrcQps::Controller src_qps_;
    float inventory_sample_rate_;
    // Cached on flush (~Geo period). Never read files on the bid hot path.
    std::atomic<float> inventory_effective_rate_;
    std::atomic<bool> inventory_disabled_;
    std::atomic<bool> inventory_disk_pressure_;
    std::atomic<std::uint64_t> inventory_error_log_ts_sec_;
    std::string inventory_out_dir_;
    Generics::Planner_var scheduler_;
    Generics::TaskRunner_var task_runner_;
  };

  using BiddingFrontendLogger_var = ReferenceCounting::SmartPtr<BiddingFrontendLogger>;
}
