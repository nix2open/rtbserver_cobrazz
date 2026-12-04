#include "LatencyHistogram.hpp"

#include <sstream>

namespace AdServer
{
  namespace
  {
    std::string
    format_le_(double seconds)
    {
      std::ostringstream out;
      out.setf(std::ios::fixed);
      out.precision(3);
      out << seconds;
      auto text = out.str();
      while (text.size() > 1 && text.back() == '0')
      {
        text.pop_back();
      }
      if (!text.empty() && text.back() == '.')
      {
        text.pop_back();
      }
      return text.empty() ? std::string("0") : text;
    }
  }

  void
  LatencyHistogram::observe(const Generics::Time& value) noexcept
  {
    observe_us(value.microseconds());
  }

  void
  LatencyHistogram::observe_us(long long microseconds) noexcept
  {
    if (microseconds < 0)
    {
      microseconds = 0;
    }

    buckets_[bucket_index_(microseconds)].fetch_add(1, std::memory_order_relaxed);
    count_.fetch_add(1, std::memory_order_relaxed);
    sum_us_.fetch_add(static_cast<std::uint64_t>(microseconds), std::memory_order_relaxed);
  }

  std::size_t
  LatencyHistogram::bucket_index_(long long microseconds) noexcept
  {
    // BOUNDARIES are seconds; compare in microseconds to avoid float on hot path.
    static constexpr std::array<long long, BOUNDARY_COUNT> BOUNDS_US = {
      1000, 2000, 3000, 5000, 7000, 10000, 15000, 20000,
      30000, 50000, 75000, 100000, 150000, 200000, 300000, 500000};

    for (std::size_t i = 0; i < BOUNDARY_COUNT; ++i)
    {
      if (microseconds <= BOUNDS_US[i])
      {
        return i;
      }
    }
    return BOUNDARY_COUNT; // +Inf
  }

  void
  LatencyHistogram::append_prometheus(
    Generics::MetricsProvider::MetricArray& result,
    const char* metric_base,
    const char* labels) const
  {
    const std::string labels_suffix = labels && labels[0] ? std::string(",") + labels : std::string();
    std::uint64_t cumulative = 0;

    result.reserve(result.size() + BUCKET_COUNT + 2);
    for (std::size_t i = 0; i < BOUNDARY_COUNT; ++i)
    {
      cumulative += buckets_[i].load(std::memory_order_relaxed);
      std::ostringstream name;
      name << metric_base << "_bucket{le=\"" << format_le_(BOUNDARIES[i]) << '"'
        << labels_suffix << '}';
      result.emplace_back(name.str(), static_cast<long>(cumulative));
    }

    cumulative += buckets_[BOUNDARY_COUNT].load(std::memory_order_relaxed);
    {
      std::ostringstream name;
      name << metric_base << "_bucket{le=\"+Inf\"" << labels_suffix << '}';
      result.emplace_back(name.str(), static_cast<long>(cumulative));
    }

    {
      std::ostringstream name;
      name << metric_base << "_sum{" << (labels ? labels : "") << '}';
      // Prometheus histogram _sum is in the same unit as le (seconds).
      const double sum_seconds =
        static_cast<double>(sum_us_.load(std::memory_order_relaxed)) / 1e6;
      result.emplace_back(name.str(), sum_seconds);
    }
    {
      std::ostringstream name;
      name << metric_base << "_count{" << (labels ? labels : "") << '}';
      result.emplace_back(
        name.str(),
        static_cast<long>(count_.load(std::memory_order_relaxed)));
    }
  }

  const char*
  processing_outcome_label(ProcessingOutcome outcome) noexcept
  {
    switch (outcome)
    {
    case ProcessingOutcome::Bid: return "bid";
    case ProcessingOutcome::Nobid: return "nobid";
    case ProcessingOutcome::Timeout: return "timeout";
    case ProcessingOutcome::Count: break;
    }
    return "unknown";
  }

  const char*
  processing_stage_label(ProcessingStage stage) noexcept
  {
    switch (stage)
    {
    case ProcessingStage::UserResolving: return "user_resolving";
    case ProcessingStage::TriggerMatch: return "trigger_match";
    case ProcessingStage::HistoryMatch: return "history_match";
    case ProcessingStage::CampaignSelection: return "campaign_selection";
    case ProcessingStage::HistoryPostMatch: return "history_post_match";
    case ProcessingStage::Response: return "response";
    case ProcessingStage::Ctr: return "ctr";
    case ProcessingStage::Auction: return "auction";
    case ProcessingStage::Count: break;
    }
    return "unknown";
  }
}
