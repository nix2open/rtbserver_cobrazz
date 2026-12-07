#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include <Frontends/Modules/BiddingFrontend/SrcQps.hpp>

namespace SQ = AdServer::Bidding::SrcQps;

namespace
{
  void
  expect(bool cond, const char* msg)
  {
    if (!cond)
    {
      throw std::runtime_error(msg);
    }
  }

  void
  test_resolve_defaults()
  {
    SQ::Config cfg;
    cfg.default_max_qps = 100;
    cfg.default_priority = 1;
    SQ::SourceSettings known;
    known.max_qps = 50;
    known.priority = 9;
    cfg.sources["good"] = known;

    const auto g = SQ::resolve_source(cfg, "good");
    expect(g.max_qps == 50, "source max_qps");
    expect(g.priority == 9, "source priority");

    const auto o = SQ::resolve_source(cfg, "other");
    expect(o.max_qps == 100, "default max_qps");
    expect(o.priority == 1, "default priority");

    const auto u = SQ::resolve_source(cfg, "");
    expect(u.max_qps == 100, "empty src uses default");
  }

  void
  test_token_bucket_unlimited()
  {
    std::atomic<std::int64_t> tokens{0};
    std::atomic<std::uint64_t> last{0};
    expect(SQ::try_take_token(0, 1, tokens, last), "max_qps=0 unlimited");
  }

  void
  test_token_bucket_limits()
  {
    std::atomic<std::int64_t> tokens{0};
    std::atomic<std::uint64_t> last{0};
    const std::uint64_t max_qps = 10;
    // First take initializes full bucket.
    expect(SQ::try_take_token(max_qps, 1'000'000'000ULL, tokens, last),
      "first take ok");

    int ok = 1;
    for (int i = 0; i < 20; ++i)
    {
      if (SQ::try_take_token(max_qps, 1'000'000'000ULL, tokens, last))
      {
        ++ok;
      }
    }
    expect(ok == 10, "burst equals max_qps over zero elapsed");

    // After 1s refill, another ~10 should pass.
    int ok2 = 0;
    for (int i = 0; i < 20; ++i)
    {
      if (SQ::try_take_token(max_qps, 2'000'000'000ULL, tokens, last))
      {
        ++ok2;
      }
    }
    expect(ok2 == 10, "refill after 1s restores max_qps");
  }

  void
  test_priority_shed_via_controller_logic()
  {
    // Pure resolve + soft-pending rule mirrored for documentation.
    SQ::Config cfg;
    cfg.enabled = true;
    cfg.default_max_qps = 0;
    cfg.default_priority = 0;
    cfg.soft_pending_ratio = 0.7;
    SQ::SourceSettings hi;
    hi.max_qps = 0;
    hi.priority = 5;
    cfg.sources["vip"] = hi;

    const auto vip = SQ::resolve_source(cfg, "vip");
    const auto bad = SQ::resolve_source(cfg, "bad");
    const unsigned long pending = 80;
    const unsigned long max_pending = 100;
    const double soft = max_pending * cfg.soft_pending_ratio;
    expect(pending > soft, "soft threshold crossed");
    expect(bad.priority <= 0, "low priority shed");
    expect(vip.priority > 0, "high priority kept");
  }

  void
  test_limit_reason_strings()
  {
    expect(std::string(SQ::limit_reason_to_string(SQ::LimitReason::MaxQps)) ==
      "MaxSrcQps", "MaxSrcQps string");
    expect(std::string(SQ::limit_reason_to_string(SQ::LimitReason::PriorityShed)) ==
      "SrcQpsPriority", "priority string");
  }
}

int
main()
{
  try
  {
    test_resolve_defaults();
    test_token_bucket_unlimited();
    test_token_bucket_limits();
    test_priority_shed_via_controller_logic();
    test_limit_reason_strings();
    std::cout << "SrcQpsTest: OK\n";
    return 0;
  }
  catch (const std::exception& e)
  {
    std::cerr << "SrcQpsTest FAILED: " << e.what() << '\n';
    return 1;
  }
}
