#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace AdServer::Bidding::BidPrice
{
  // Bump when decision / feature contract changes (logged on bid + win).
  constexpr unsigned long ENGINE_VERSION = 2;

  enum class Mode
  {
    Off = 0,
    Shadow,
    Margin,
    Optimal
  };

  struct SourceSettings
  {
    Mode mode = Mode::Off;
    int percent = 0;
  };

  // Hour + budget-aware shade pressure (bid_price.json "schedule").
  // Absent / enabled=false → root max_shade / min_wr_ratio only.
  struct ScheduleConfig
  {
    bool enabled = false;
    // Only "Europe/Moscow" (fixed UTC+3) is supported; other TZ disables schedule.
    std::string timezone = "Europe/Moscow";
    int peak_start_hour = 0; // inclusive [0,23]
    int peak_end_hour = 9; // exclusive
    double peak_max_shade = 0.70;
    double peak_min_wr_ratio = 0.55;
    double offpeak_max_shade = 0.50;
    double offpeak_min_wr_ratio = 0.75;
    double budget_catchup_fill_below = 0.50;
    double catchup_max_shade = 0.20;
    double catchup_min_wr_ratio = 0.90;
    double catchup_ramp_hours = 6.0;
  };

  struct EffectiveKnobs
  {
    double max_shade = 0.30;
    double min_wr_ratio = 0.85;
  };

  struct Config
  {
    Mode default_mode = Mode::Off;
    int default_percent = 0;
    double max_uplift = 0.15;
    double max_shade = 0.30;
    // Reject recommend candidates with P(win) < min_wr_ratio * P(win|original).
    double min_wr_ratio = 0.85;
    // Grid step for u in recommend (relative to original). Must be > 0.
    double shade_step = 0.05;
    ScheduleConfig schedule;
    std::unordered_map<std::string, SourceSettings> sources;
  };

  struct Input
  {
    std::string_view request_id;
    std::string_view source_id;
    std::string_view deal_id;
    std::optional<long> auction_type; // nullopt = unknown
    std::string_view bidfloor_cur;
    std::string_view bid_currency;
    double bidfloor = 0;
    double original_price = 0;
    // If set, skips Model::recommend (tests / precomputed).
    std::optional<double> model_price;
    // CCG daily spend / daily_budget from Billing (nullopt = unknown).
    std::optional<double> daily_fill_ratio;
    // Local hour 0..23 in schedule TZ; nullopt → wall clock (MSK).
    std::optional<int> local_hour;
  };

  struct Decision
  {
    double sent_price = 0;
    double original_price = 0;
    std::optional<double> model_price;
    Mode mode = Mode::Off;
    int percent = 0;
    std::string bucket; // treated | holdout | ""
    std::string reason;
    bool should_log = false;
    bool change_price = false; // true only for margin/optimal treated
  };

  // Logistic P(win|price) model (JSON at bid_price_model.bin path).
  struct LogitParams
  {
    double intercept = 0;
    double log_price = 0;
    double log_original = 0;
  };

  class Model
  {
  public:
    bool
    loaded() const noexcept;

    void
    clear() noexcept;

    // JSON: {"version":1,"type":"price_logit","global":{...},"sources":{"adr":{...}}}
    // Each block: intercept, log_price, log_original.
    bool
    load_json_file(const char* path) noexcept;

    double
    p_win(
      std::string_view source_id,
      double price,
      double original_price) const noexcept;

    // Grid §6: max P(win)*(original-price) within shade/uplift by mode.
    std::optional<double>
    recommend(
      const Config& config,
      Mode mode,
      std::string_view source_id,
      double original_price,
      double bidfloor) const noexcept;

  private:
    bool loaded_ = false;
    LogitParams global_{};
    std::unordered_map<std::string, LogitParams> sources_;
  };

  const char*
  mode_to_string(Mode mode) noexcept;

  Mode
  parse_mode(std::string_view value) noexcept;

  // Stable bucket: hash(request_id) % 100 < percent → treated.
  bool
  is_treated(std::string_view request_id, int percent) noexcept;

  // Separate hash for log sampling (request_id + ":log").
  bool
  keep_log_sample(std::string_view request_id, double rate) noexcept;

  SourceSettings
  resolve_source(const Config& config, std::string_view source_id) noexcept;

  // Current hour in Europe/Moscow (UTC+3, no DST).
  int
  moscow_hour_now() noexcept;

  // Resolve max_shade / min_wr_ratio from schedule + fill (see BID_PRICE_SPEC §5).
  EffectiveKnobs
  resolve_effective_knobs(
    const Config& config,
    int local_hour,
    std::optional<double> daily_fill_ratio) noexcept;

  // Pure decision for unit tests. Does not touch files.
  // change_price only in margin/optimal when model_price is present.
  Decision
  evaluate(const Config& config, const Input& input, bool disabled) noexcept;

  // Hot-reloadable controller: disable file + bid_price.json + model.
  // Hot path (evaluate) never does disk IO and only copies shared_ptr snapshots.
  class Controller
  {
  public:
    Controller();

    void
    reload() noexcept;

    bool
    disabled() const noexcept;

    Config
    config() const noexcept;

    Decision
    evaluate(const Input& input) noexcept;

    // Per-source bid counter for log sampling threshold (§7).
    void
    note_bid(std::string_view source_id) noexcept;

    bool
    should_write_log(std::string_view source_id, std::string_view request_id) noexcept;

  private:
    mutable std::mutex lock_;
    std::shared_ptr<const Config> config_;
    std::shared_ptr<const Model> model_;
    bool disabled_ = false;
    std::uint64_t config_mtime_ns_ = 0;
    std::uint64_t model_mtime_ns_ = 0;

    struct SourceRate
    {
      std::atomic<std::uint64_t> window_start_sec{0};
      std::atomic<std::uint64_t> count{0};
    };

    // Fixed small map under mutex for rate windows.
    std::unordered_map<std::string, std::unique_ptr<SourceRate>> rates_;
  };
}
