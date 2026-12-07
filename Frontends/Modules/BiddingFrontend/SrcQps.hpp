#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace AdServer::Bidding::SrcQps
{
  constexpr const char* UNKNOWN_SOURCE = "_unknown";

  struct SourceSettings
  {
    // 0 = unlimited when admission enabled for this source.
    std::uint64_t max_qps = 0;
    int priority = 0;
  };

  struct Config
  {
    bool enabled = false;
    std::uint64_t default_max_qps = 0;
    int default_priority = 0;
    // When pending_ratio exceeds this, only sources with priority > 0 pass
    // (in addition to their max_qps). Default 0.7.
    double soft_pending_ratio = 0.7;
    std::unordered_map<std::string, SourceSettings> sources;
  };

  enum class LimitReason
  {
    None = 0,
    Disabled,
    MaxQps,
    PriorityShed
  };

  struct AdmitResult
  {
    bool ok = true;
    LimitReason reason = LimitReason::None;
  };

  SourceSettings
  resolve_source(const Config& config, std::string_view source_id) noexcept;

  const char*
  limit_reason_to_string(LimitReason reason) noexcept;

  // Pure token-bucket check for tests. tokens/last_ns mutated in place.
  bool
  try_take_token(
    std::uint64_t max_qps,
    std::uint64_t now_ns,
    std::atomic<std::int64_t>& tokens_milli,
    std::atomic<std::uint64_t>& last_refill_ns) noexcept;

  // Hot-reloadable controller: disable file + src_qps.json.
  // Hot path (try_admit) never does disk IO.
  class Controller
  {
  public:
    Controller();

    void
    reload() noexcept;

    bool
    disabled() const noexcept;

    bool
    active() const noexcept;

    Config
    config() const noexcept;

    // pending_count / max_pending used for priority shed. Pass 0/0 to skip shed.
    AdmitResult
    try_admit(
      std::string_view source_id,
      unsigned long pending_count = 0,
      unsigned long max_pending = 0) noexcept;

    std::uint64_t
    effective_max_qps(std::string_view source_id) const noexcept;

  private:
    struct Bucket
    {
      std::atomic<std::int64_t> tokens_milli{0};
      std::atomic<std::uint64_t> last_refill_ns{0};
      std::uint64_t max_qps = 0;
      int priority = 0;
    };

    using BucketMap = std::unordered_map<std::string, std::unique_ptr<Bucket>>;

    Bucket&
    bucket_for_(std::string_view source_id, const Config& config);

    mutable std::mutex lock_;
    std::shared_ptr<const Config> config_;
    BucketMap buckets_;
    bool disabled_ = false;
    std::uint64_t config_mtime_ns_ = 0;
  };
}
