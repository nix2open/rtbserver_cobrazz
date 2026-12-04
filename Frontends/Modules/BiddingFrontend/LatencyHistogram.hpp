#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include <Generics/MetricsProvider.hpp>
#include <Generics/Time.hpp>

namespace AdServer
{
  // Fixed-bucket latency histogram for Prometheus exposition.
  // observe() is O(1) atomics — safe on the bid hot path without sampling.
  class LatencyHistogram
  {
  public:
    static constexpr std::size_t BOUNDARY_COUNT = 16;
    static constexpr std::size_t BUCKET_COUNT = BOUNDARY_COUNT + 1; // +Inf

    // Seconds. Tuned for RTB FE/CM stages (sub-ms … 500ms).
    static constexpr std::array<double, BOUNDARY_COUNT> BOUNDARIES = {
      0.001, 0.002, 0.003, 0.005, 0.007, 0.010, 0.015, 0.020,
      0.030, 0.050, 0.075, 0.100, 0.150, 0.200, 0.300, 0.500};

    void
    observe(const Generics::Time& value) noexcept;

    void
    observe_us(long long microseconds) noexcept;

    void
    append_prometheus(
      Generics::MetricsProvider::MetricArray& result,
      const char* metric_base,
      const char* labels) const;

  private:
    std::array<std::atomic<std::uint64_t>, BUCKET_COUNT> buckets_{};
    std::atomic<std::uint64_t> count_{0};
    std::atomic<std::uint64_t> sum_us_{0};

    static std::size_t
    bucket_index_(long long microseconds) noexcept;
  };

  enum class ProcessingOutcome : std::uint8_t
  {
    Bid = 0,
    Nobid = 1,
    Timeout = 2,
    Count = 3
  };

  enum class ProcessingStage : std::uint8_t
  {
    UserResolving = 0,
    TriggerMatch = 1,
    HistoryMatch = 2,
    CampaignSelection = 3,
    HistoryPostMatch = 4,
    Response = 5,
    Ctr = 6,
    Auction = 7,
    Count = 8
  };

  const char*
  processing_outcome_label(ProcessingOutcome outcome) noexcept;

  const char*
  processing_stage_label(ProcessingStage stage) noexcept;
}
