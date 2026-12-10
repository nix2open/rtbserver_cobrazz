#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <utility>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>

#include <Commons/DelegateTaskGoal.hpp>
#include <Generics/Hash.hpp>
#include <Generics/Time.hpp>

#include "BiddingFrontendLogger.hpp"

namespace AdServer::Bidding
{
  namespace
  {
    const char ASPECT[] = "BiddingFrontendLogger";
    const Generics::Time RESCHEDULE_AFTER_ERROR(10);

    // Kill-switch: touch this file to stop sampling without restart.
    const char INVENTORY_DISABLE_FILE[] =
      "/opt/foros/server/var/run/inventory_sample.disable";
    // Optional rate override (single float, e.g. "0.02" or "0").
    const char INVENTORY_RATE_FILE[] =
      "/opt/foros/server/etc/inventory_sample.rate";
    // Allow rates above HARD_MAX (deep_dive / full_audit) without rebuild.
    const char INVENTORY_ALLOW_HIGH_RATE_FILE[] =
      "/opt/foros/server/etc/inventory_sample.allow_high_rate";

    // Default hard ceiling on FE: protects RAM FS / SyncLogs / bid latency.
    // Ops can raise via allow_high_rate file (still clamped to 1.0).
    constexpr float INVENTORY_HARD_MAX_RATE = 0.05f;
    // Auto-disable writing when free space under out dir drops below this.
    constexpr std::uint64_t INVENTORY_MIN_FREE_BYTES = 256ULL * 1024ULL * 1024ULL;
    // Do not spam FCGIRtbServer logs on repeated sample failures.
    constexpr std::uint64_t INVENTORY_ERROR_LOG_PERIOD_SEC = 60;

    bool
    file_exists_(const char* path) noexcept
    {
      struct stat st;
      return ::stat(path, &st) == 0;
    }

    std::string
    replace_log_leaf_(
      const std::string& log_root,
      const char* ram_leaf,
      const char* leaf)
    {
      std::string out = log_root;
      const std::string geo_ram = "/Geo.ram";
      const std::string geo = "/Geo";
      if (out.size() >= geo_ram.size() &&
        out.compare(out.size() - geo_ram.size(), geo_ram.size(), geo_ram) == 0)
      {
        out.replace(out.size() - geo_ram.size(), geo_ram.size(), ram_leaf);
      }
      else if (out.size() >= geo.size() &&
        out.compare(out.size() - geo.size(), geo.size(), geo) == 0)
      {
        out.replace(out.size() - geo.size(), geo.size(), leaf);
      }
      else
      {
        out += leaf;
      }
      return out;
    }

    std::string
    make_inventory_out_dir_(const std::string& log_root)
    {
      return replace_log_leaf_(log_root, "/InventorySample.ram", "/InventorySample");
    }

    std::string
    bid_price_out_dir_(const std::string& log_root)
    {
      return replace_log_leaf_(log_root, "/BidPriceEvent.ram", "/BidPriceEvent");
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

    float
    read_rate_override_(float fallback) noexcept
    {
      std::ifstream in(INVENTORY_RATE_FILE);
      if (!in)
      {
        return fallback;
      }

      float rate = fallback;
      in >> rate;
      if (!in.fail())
      {
        return rate;
      }
      return fallback;
    }

    bool
    low_free_space_(const std::string& path) noexcept
    {
      if (path.empty())
      {
        return false;
      }

      struct statvfs st;
      if (::statvfs(path.c_str(), &st) != 0)
      {
        return false;
      }

      const auto free_bytes =
        static_cast<std::uint64_t>(st.f_bavail) *
        static_cast<std::uint64_t>(st.f_frsize);
      return free_bytes < INVENTORY_MIN_FREE_BYTES;
    }
  }

  BiddingFrontendLogger::GeoParams::GeoParams()
    : ip(arena.arena()),
      source(arena.arena()),
      type(arena.arena()),
      country(arena.arena()),
      region(arena.arena()),
      city(arena.arena())
  {}

  BiddingFrontendLogger::InventorySampleParams::InventorySampleParams()
    : request_id(arena.arena()),
      ssp_id(arena.arena()),
      inventory_type(arena.arena()),
      country(arena.arena()),
      region(arena.arena()),
      device_type(arena.arena()),
      os(arena.arena()),
      ad_format(arena.arena()),
      size(arena.arena()),
      publisher_id(arena.arena()),
      domain(arena.arena()),
      app_bundle(arena.arena()),
      tag_id(arena.arena()),
      deal_id(arena.arena()),
      bidfloor_cur(arena.arena()),
      make(arena.arena()),
      model(arena.arena()),
      os_version(arena.arena()),
      carrier(arena.arena()),
      language(arena.arena()),
      connection_type(arena.arena()),
      api(arena.arena()),
      auction_type(arena.arena()),
      private_auction(arena.arena()),
      instl(arena.arena()),
      rewarded(arena.arena()),
      skippable(arena.arena()),
      video_placement(arena.arena()),
      secure(arena.arena()),
      has_device_id(arena.arena())
  {}

  BiddingFrontendLogger::BidPriceEventParams::BidPriceEventParams()
    : request_id(arena.arena()),
      source_id(arena.arena()),
      tag_id(arena.arena()),
      size(arena.arena()),
      format(arena.arena()),
      country(arena.arena()),
      device_type(arena.arena()),
      mode(arena.arena()),
      bucket(arena.arena()),
      reason(arena.arena())
  {}

  float
  BiddingFrontendLogger::clamp_sample_rate_(float rate, bool allow_high) noexcept
  {
    if (rate < 0.0f)
    {
      rate = 0.0f;
    }
    if (rate > 1.0f)
    {
      rate = 1.0f;
    }
    if (!allow_high && rate > INVENTORY_HARD_MAX_RATE)
    {
      rate = INVENTORY_HARD_MAX_RATE;
    }
    return rate;
  }

  BiddingFrontendLogger::BiddingFrontendLogger(
    Generics::ActiveObjectCallback* callback,
    Logging::Logger* logger,
    const std::string& log_root,
    const Generics::Time& geo_period,
    unsigned long geo_shards,
    float inventory_sample_rate)
    : logger_(ReferenceCounting::add_ref(logger)),
      inventory_sample_rate_(inventory_sample_rate),
      inventory_effective_rate_(0.0f),
      inventory_disabled_(true),
      inventory_disk_pressure_(false),
      inventory_error_log_ts_sec_(0),
      scheduler_(new Generics::Planner(callback)),
      task_runner_(new Generics::TaskRunner(callback, 1))
  {
    geo_logger_ = new GeoLogHolder(
      AdServer::LogProcessing::LogFlushTraits(geo_period, log_root.c_str()),
      GeoSavePolicy(),
      geo_shards);

    inventory_out_dir_ = make_inventory_out_dir_(log_root);
    mkdir_p_(inventory_out_dir_);
    inventory_logger_ = new InventoryLogHolder(
      AdServer::LogProcessing::LogFlushTraits(geo_period, inventory_out_dir_.c_str()),
      InventorySavePolicy(),
      1);

    const std::string bid_out = bid_price_out_dir_(log_root);
    mkdir_p_(bid_out);
    bid_price_logger_ = new BidPriceLogHolder(
      AdServer::LogProcessing::LogFlushTraits(geo_period, bid_out.c_str()),
      BidPriceSavePolicy(),
      1);

    reload_inventory_controls_();
    bid_price_.reload();
    src_qps_.reload();

    add_child_object(scheduler_.in());
    add_child_object(task_runner_.in());

    Commons::make_repeating_task(
      std::bind(&BiddingFrontendLogger::flush_logs_, this),
      task_runner_,
      scheduler_)->schedule(geo_period);
  }

  bool
  BiddingFrontendLogger::keep_sample_(
    const std::string_view request_id,
    float sample_rate) noexcept
  {
    if (sample_rate >= 1.0f)
    {
      return true;
    }

    if (sample_rate <= 0.0f || request_id.empty())
    {
      return false;
    }

    // Murmur64Hash commits into `hash` in destructor — must end scope first.
    size_t hash = 0;
    {
      Generics::Murmur64Hash hasher(hash);
      hash_add(hasher, String::SubString(request_id.data(), request_id.size()));
    }

    const auto threshold =
      static_cast<unsigned long long>(sample_rate * 1000000.0f + 0.5f);
    return (static_cast<unsigned long long>(hash) % 1000000ULL) < threshold;
  }

  bool
  BiddingFrontendLogger::should_keep_inventory_sample(
    std::string_view request_id) const noexcept
  {
    if (inventory_disabled_.load(std::memory_order_relaxed) ||
      inventory_disk_pressure_.load(std::memory_order_relaxed))
    {
      return false;
    }

    const float rate = inventory_effective_rate_.load(std::memory_order_relaxed);
    if (rate <= 0.0f)
    {
      return false;
    }

    return keep_sample_(request_id, rate);
  }

  void
  BiddingFrontendLogger::reload_inventory_controls_() noexcept
  {
    const bool disabled = file_exists_(INVENTORY_DISABLE_FILE);
    const bool allow_high = file_exists_(INVENTORY_ALLOW_HIGH_RATE_FILE);
    const float raw = read_rate_override_(inventory_sample_rate_);
    const float rate = clamp_sample_rate_(raw, allow_high);
    const bool disk_pressure = low_free_space_(inventory_out_dir_);

    const bool was_pressure =
      inventory_disk_pressure_.load(std::memory_order_relaxed);
    inventory_disabled_.store(disabled, std::memory_order_relaxed);
    inventory_effective_rate_.store(rate, std::memory_order_relaxed);
    inventory_disk_pressure_.store(disk_pressure, std::memory_order_relaxed);

    if (logger_ && disk_pressure && !was_pressure && should_log_inventory_issue_())
    {
      Stream::Error ostr;
      ostr << "BiddingFrontendLogger: InventorySample auto-paused: "
        "low free space under out dir (<256MiB). "
        "Use inventory_sample_ctl.sh purge/off.";
      logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
    }
    else if (logger_ && !disk_pressure && was_pressure &&
      should_log_inventory_issue_())
    {
      Stream::Error ostr;
      ostr << "BiddingFrontendLogger: InventorySample disk pressure cleared; "
        "sampling resumes.";
      logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
    }
  }

  bool
  BiddingFrontendLogger::should_log_inventory_issue_() noexcept
  {
    const std::uint64_t now_sec =
      static_cast<std::uint64_t>(Generics::Time::get_time_of_day().tv_sec);
    std::uint64_t prev =
      inventory_error_log_ts_sec_.load(std::memory_order_relaxed);
    if (now_sec < prev + INVENTORY_ERROR_LOG_PERIOD_SEC)
    {
      return false;
    }

    return inventory_error_log_ts_sec_.compare_exchange_strong(
      prev, now_sec, std::memory_order_relaxed);
  }

  void
  BiddingFrontendLogger::process_geo(GeoParams&& params) noexcept
  {
    if (params.ip.empty())
    {
      return;
    }

    try
    {
      AdServer::LogProcessing::GeoLoggerKey key(
        std::string(params.ip.data(), params.ip.size()),
        std::string(params.source.data(), params.source.size()));

      AdServer::LogProcessing::GeoLoggerData data;
      data.lat = params.lat;
      data.lon = params.lon;
      data.type.assign(params.type.data(), params.type.size());
      data.country.assign(params.country.data(), params.country.size());
      data.region.assign(params.region.data(), params.region.size());
      data.city.assign(params.city.data(), params.city.size());

      geo_logger_->add_record(std::move(key), std::move(data));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_ && should_log_inventory_issue_())
      {
        Stream::Error ostr;
        ostr << "BiddingFrontendLogger::process_geo(): eh::Exception caught: "
          << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
    }
  }

  void
  BiddingFrontendLogger::process_inventory_sample(InventorySampleParams&& params) noexcept
  {
    try
    {
      // Defense in depth: Core should already have called should_keep_*.
      if (inventory_disabled_.load(std::memory_order_relaxed) ||
        inventory_disk_pressure_.load(std::memory_order_relaxed))
      {
        return;
      }

      const float rate = inventory_effective_rate_.load(std::memory_order_relaxed);
      if (rate <= 0.0f)
      {
        return;
      }

      AdServer::LogProcessing::InventorySampleData data;
      data.time = Generics::Time::get_time_of_day();
      data.request_id.assign(params.request_id.data(), params.request_id.size());
      data.sample_rate = rate;
      data.sample_tier = "planning";
      data.ssp_id.assign(params.ssp_id.data(), params.ssp_id.size());
      data.inventory_type.assign(
        params.inventory_type.data(), params.inventory_type.size());
      data.country.assign(params.country.data(), params.country.size());
      data.region.assign(params.region.data(), params.region.size());
      data.device_type.assign(params.device_type.data(), params.device_type.size());
      data.os.assign(params.os.data(), params.os.size());
      data.ad_format.assign(params.ad_format.data(), params.ad_format.size());
      data.size.assign(params.size.data(), params.size.size());
      data.publisher_id.assign(params.publisher_id.data(), params.publisher_id.size());
      data.domain.assign(params.domain.data(), params.domain.size());
      data.app_bundle.assign(params.app_bundle.data(), params.app_bundle.size());
      data.tag_id.assign(params.tag_id.data(), params.tag_id.size());
      data.user_known = params.user_known;
      data.deal_id.assign(params.deal_id.data(), params.deal_id.size());
      data.bidfloor_cur.assign(params.bidfloor_cur.data(), params.bidfloor_cur.size());
      data.bidfloor = params.bidfloor;
      data.uid_hash = params.uid_hash;
      data.make.assign(params.make.data(), params.make.size());
      data.model.assign(params.model.data(), params.model.size());
      data.os_version.assign(params.os_version.data(), params.os_version.size());
      data.carrier.assign(params.carrier.data(), params.carrier.size());
      data.language.assign(params.language.data(), params.language.size());
      data.connection_type.assign(
        params.connection_type.data(), params.connection_type.size());
      data.api.assign(params.api.data(), params.api.size());
      data.auction_type.assign(params.auction_type.data(), params.auction_type.size());
      data.private_auction.assign(
        params.private_auction.data(), params.private_auction.size());
      data.instl.assign(params.instl.data(), params.instl.size());
      data.rewarded.assign(params.rewarded.data(), params.rewarded.size());
      data.skippable.assign(params.skippable.data(), params.skippable.size());
      data.video_placement.assign(
        params.video_placement.data(), params.video_placement.size());
      data.secure.assign(params.secure.data(), params.secure.size());
      data.has_device_id.assign(
        params.has_device_id.data(), params.has_device_id.size());

      inventory_logger_->add_record(std::move(data));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_ && should_log_inventory_issue_())
      {
        Stream::Error ostr;
        ostr << "BiddingFrontendLogger::process_inventory_sample(): "
          "eh::Exception caught: " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
    }
  }

  void
  BiddingFrontendLogger::process_bid_price_event(BidPriceEventParams&& params) noexcept
  {
    try
    {
      AdServer::LogProcessing::BidPriceEventData data;
      data.time = Generics::Time::get_time_of_day();
      data.request_id.assign(params.request_id.data(), params.request_id.size());
      data.source_id.assign(params.source_id.data(), params.source_id.size());
      data.tag_id.assign(params.tag_id.data(), params.tag_id.size());
      data.size.assign(params.size.data(), params.size.size());
      data.format.assign(params.format.data(), params.format.size());
      data.country.assign(params.country.data(), params.country.size());
      data.device_type.assign(params.device_type.data(), params.device_type.size());
      data.at = params.at;
      data.bidfloor = params.bidfloor;
      data.pub_payout_price = params.pub_payout_price;
      data.original_price = params.original_price;
      data.model_price = params.model_price;
      data.has_model_price = params.has_model_price;
      data.sent_price = params.sent_price;
      data.mode.assign(params.mode.data(), params.mode.size());
      data.percent = params.percent;
      data.bucket.assign(params.bucket.data(), params.bucket.size());
      data.reason.assign(params.reason.data(), params.reason.size());
      data.engine_version = params.engine_version;
      data.won = -1;

      bid_price_logger_->add_record(std::move(data));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_ && should_log_inventory_issue_())
      {
        Stream::Error ostr;
        ostr << "BiddingFrontendLogger::process_bid_price_event(): "
          "eh::Exception caught: " << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }
    }
  }

  Generics::Time
  BiddingFrontendLogger::flush_logs_() noexcept
  {
    try
    {
      reload_inventory_controls_();
      bid_price_.reload();
      src_qps_.reload();

      const Generics::Time now = Generics::Time::get_time_of_day();
      const Generics::Time geo_next = geo_logger_->flush_if_required(now);
      const Generics::Time inv_next = inventory_logger_->flush_if_required(now);
      const Generics::Time bid_next = bid_price_logger_->flush_if_required(now);
      return std::min(geo_next, std::min(inv_next, bid_next));
    }
    catch (const eh::Exception& ex)
    {
      if (logger_ && should_log_inventory_issue_())
      {
        Stream::Error ostr;
        ostr << "BiddingFrontendLogger::flush_logs_(): eh::Exception caught: "
          << ex.what();
        logger_->log(ostr.str(), Logging::Logger::WARNING, ASPECT);
      }

      return Generics::Time::get_time_of_day() + RESCHEDULE_AFTER_ERROR;
    }
  }
}
