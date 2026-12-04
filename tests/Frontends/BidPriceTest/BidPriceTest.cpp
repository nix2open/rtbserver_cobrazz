#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include <Frontends/Modules/BiddingFrontend/BidPrice.hpp>

namespace BP = AdServer::Bidding::BidPrice;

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
  test_empty_at_not_first_price()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Shadow;
    cfg.default_percent = 100;

    BP::Input in;
    in.request_id = "req-at-missing";
    in.source_id = "adr";
    in.original_price = 10.0;
    in.auction_type = std::nullopt;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.should_log, "missing at should still log when source enabled");
    expect(d.reason == "not_first_price", "empty at must not become first-price");
    expect(d.sent_price == in.original_price, "price unchanged for missing at");
    expect(!d.change_price, "phase1 must not change price");
  }

  void
  test_deal_keeps_price()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Shadow;
    cfg.default_percent = 100;

    BP::Input in;
    in.request_id = "req-deal";
    in.source_id = "adr";
    in.deal_id = "deal-1";
    in.auction_type = 1;
    in.original_price = 12.5;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.reason == "deal", "deal_id must yield reason=deal");
    expect(d.sent_price == in.original_price, "deal keeps original price");
  }

  void
  test_disable_kills_log()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Shadow;
    cfg.default_percent = 100;

    BP::Input in;
    in.request_id = "req-off";
    in.source_id = "adr";
    in.auction_type = 1;
    in.original_price = 9.0;

    const BP::Decision d = BP::evaluate(cfg, in, true);
    expect(!d.should_log, "disable must kill calculation log");
    expect(d.reason == "off", "disable reason is off");
    expect(d.sent_price == in.original_price, "disable keeps price");
  }

  void
  test_percent_zero_no_log()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Shadow;
    cfg.default_percent = 0;

    BP::Input in;
    in.request_id = "req-p0";
    in.source_id = "adr";
    in.auction_type = 1;
    in.original_price = 1.0;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(!d.should_log, "percent=0 must not log");
  }

  void
  test_source_percent_replaces_default()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Off;
    cfg.default_percent = 100;
    BP::SourceSettings adr;
    adr.mode = BP::Mode::Shadow;
    adr.percent = 10;
    cfg.sources["adr"] = adr;

    const BP::SourceSettings got = BP::resolve_source(cfg, "adr");
    expect(got.percent == 10, "source percent replaces default");
    expect(got.mode == BP::Mode::Shadow, "source mode replaces default");

    const BP::SourceSettings other = BP::resolve_source(cfg, "slt");
    expect(other.mode == BP::Mode::Off, "missing source uses default_mode");
    expect(other.percent == 100, "missing source uses default_percent");
  }

  void
  test_stable_bucket()
  {
    const std::string rid = "stable-request-id-42";
    const bool a = BP::is_treated(rid, 10);
    const bool b = BP::is_treated(rid, 10);
    expect(a == b, "same request_id must map to same bucket");

    int treated = 0;
    for (int i = 0; i < 10000; ++i)
    {
      const std::string id = "rid-" + std::to_string(i);
      if (BP::is_treated(id, 10))
      {
        ++treated;
      }
    }
    expect(treated >= 800 && treated <= 1200,
      "percent=10 over 10k ids should land near 8-12%");
  }

  void
  test_percent_100_all_treated()
  {
    for (int i = 0; i < 100; ++i)
    {
      const std::string id = "all-" + std::to_string(i);
      expect(BP::is_treated(id, 100), "percent=100 must treat all");
    }
  }

  void
  test_at2_not_first_price()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Shadow;
    cfg.default_percent = 100;

    BP::Input in;
    in.request_id = "req-at2";
    in.source_id = "adr";
    in.auction_type = 2;
    in.original_price = 3.0;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.reason == "not_first_price", "at=2 must not change");
    expect(d.sent_price == in.original_price, "at=2 keeps price");
  }

  void
  test_shadow_treated()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Shadow;
    cfg.default_percent = 100;

    BP::Input in;
    in.request_id = "req-shadow";
    in.source_id = "adr";
    in.auction_type = 1;
    in.bidfloor_cur = "RUB";
    in.bid_currency = "RUB";
    in.original_price = 5.0;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.bucket == "treated", "percent=100 is treated");
    expect(d.reason == "shadow", "shadow without model");
    expect(d.sent_price == d.original_price, "shadow keeps original in JSON path");
  }

  void
  test_margin_shades_below()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Margin;
    cfg.default_percent = 100;
    cfg.max_shade = 0.30;

    BP::Input in;
    in.request_id = "req-margin";
    in.source_id = "adr";
    in.auction_type = 1;
    in.bidfloor_cur = "RUB";
    in.bid_currency = "RUB";
    in.bidfloor = 1.0;
    in.original_price = 10.0;
    in.model_price = 7.0;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.change_price, "margin below original must change");
    expect(d.reason == "shaded", "margin shade reason");
    expect(d.sent_price == 7.0, "margin sends model price");
  }

  void
  test_margin_keeps_when_model_higher()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Margin;
    cfg.default_percent = 100;

    BP::Input in;
    in.request_id = "req-kept";
    in.source_id = "adr";
    in.auction_type = 1;
    in.bidfloor_cur = "RUB";
    in.bid_currency = "RUB";
    in.original_price = 10.0;
    in.model_price = 12.0;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(!d.change_price, "margin must not raise");
    expect(d.reason == "kept", "margin keep reason");
    expect(d.sent_price == 10.0, "margin keeps original");
  }

  void
  test_margin_respects_max_shade()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Margin;
    cfg.default_percent = 100;
    cfg.max_shade = 0.30;

    BP::Input in;
    in.request_id = "req-shade-floor";
    in.source_id = "adr";
    in.auction_type = 1;
    in.bidfloor_cur = "RUB";
    in.bid_currency = "RUB";
    in.bidfloor = 1.0;
    in.original_price = 10.0;
    in.model_price = 1.0; // would be 10% of original without max_shade

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.change_price, "still shades");
    expect(std::fabs(d.sent_price - 7.0) < 1e-9, "not below original*(1-max_shade)");
  }

  void
  test_optimal_can_raise()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Optimal;
    cfg.default_percent = 100;
    cfg.max_uplift = 0.15;

    BP::Input in;
    in.request_id = "req-raise";
    in.source_id = "adr";
    in.auction_type = 1;
    in.bidfloor_cur = "RUB";
    in.bid_currency = "RUB";
    in.original_price = 10.0;
    in.model_price = 12.0;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.change_price, "optimal may raise");
    expect(d.reason == "raised", "optimal raise reason");
    expect(std::fabs(d.sent_price - 11.5) < 1e-9, "capped by max_uplift");
  }

  void
  test_recommend_deeper_shade_with_lower_min_wr_ratio()
  {
    // Elasticity: deeper shade fails min_wr_ratio=0.85 around -0.20,
    // but still passes 0.75 down to about -0.25.
    const char* path = "/tmp/bid_price_model_test_min_wr.json";
    {
      std::ofstream out(path);
      out <<
        R"({"version":1,"type":"price_logit","global":)"
        R"({"intercept":-3.453877639,"log_price":1.5,"log_original":0.0},)"
        R"("sources":{}})";
      expect(static_cast<bool>(out), "write temp model");
    }

    BP::Model model;
    expect(model.load_json_file(path), "load temp model");
    std::remove(path);

    BP::Config cfg;
    cfg.max_shade = 0.50;
    cfg.min_wr_ratio = 0.85;
    const auto tight = model.recommend(cfg, BP::Mode::Margin, "btw", 10.0, 0.0);
    expect(tight.has_value(), "tight recommend");
    expect(std::fabs(*tight - 8.5) < 1e-9, "0.85 wr gate caps near 15% shade");

    cfg.min_wr_ratio = 0.75;
    const auto loose = model.recommend(cfg, BP::Mode::Margin, "btw", 10.0, 0.0);
    expect(loose.has_value(), "loose recommend");
    expect(*loose + 1e-9 < *tight, "lower min_wr_ratio allows deeper shade");
    expect(std::fabs(*loose - 7.5) < 1e-9, "0.75 wr gate reaches ~25% shade");
  }

  void
  test_schedule_peak_knobs()
  {
    BP::Config cfg;
    cfg.max_shade = 0.30;
    cfg.min_wr_ratio = 0.85;
    cfg.schedule.enabled = true;
    cfg.schedule.timezone = "Europe/Moscow";
    cfg.schedule.peak_start_hour = 0;
    cfg.schedule.peak_end_hour = 9;
    cfg.schedule.peak_max_shade = 0.70;
    cfg.schedule.peak_min_wr_ratio = 0.55;
    cfg.schedule.offpeak_max_shade = 0.40;
    cfg.schedule.offpeak_min_wr_ratio = 0.80;

    const BP::EffectiveKnobs peak =
      BP::resolve_effective_knobs(cfg, 7, std::nullopt);
    expect(std::fabs(peak.max_shade - 0.70) < 1e-9, "peak max_shade");
    expect(std::fabs(peak.min_wr_ratio - 0.55) < 1e-9, "peak min_wr");

    const BP::EffectiveKnobs off =
      BP::resolve_effective_knobs(cfg, 12, std::nullopt);
    expect(std::fabs(off.max_shade - 0.40) < 1e-9, "offpeak without fill");
    expect(std::fabs(off.min_wr_ratio - 0.80) < 1e-9, "offpeak wr without fill");
  }

  void
  test_schedule_catchup_lerp()
  {
    BP::Config cfg;
    cfg.schedule.enabled = true;
    cfg.schedule.timezone = "Europe/Moscow";
    cfg.schedule.peak_start_hour = 0;
    cfg.schedule.peak_end_hour = 9;
    cfg.schedule.offpeak_max_shade = 0.50;
    cfg.schedule.offpeak_min_wr_ratio = 0.75;
    cfg.schedule.budget_catchup_fill_below = 0.50;
    cfg.schedule.catchup_max_shade = 0.20;
    cfg.schedule.catchup_min_wr_ratio = 0.90;
    cfg.schedule.catchup_ramp_hours = 6.0;

    // hour=12 → progress=(12-9)/6=0.5; fill=0.25 → under=(0.5-0.25)/0.5=0.5; t=0.25
    const BP::EffectiveKnobs mid =
      BP::resolve_effective_knobs(cfg, 12, 0.25);
    expect(std::fabs(mid.max_shade - 0.425) < 1e-9, "catchup lerp shade");
    expect(std::fabs(mid.min_wr_ratio - 0.7875) < 1e-9, "catchup lerp wr");

    const BP::EffectiveKnobs filled =
      BP::resolve_effective_knobs(cfg, 12, 0.80);
    expect(std::fabs(filled.max_shade - 0.50) < 1e-9, "fill>=threshold stays offpeak");

    const BP::EffectiveKnobs no_fill =
      BP::resolve_effective_knobs(cfg, 12, std::nullopt);
    expect(std::fabs(no_fill.max_shade - 0.50) < 1e-9, "unknown fill stays offpeak");
  }

  void
  test_schedule_disabled_uses_root()
  {
    BP::Config cfg;
    cfg.max_shade = 0.33;
    cfg.min_wr_ratio = 0.88;
    cfg.schedule.enabled = false;
    cfg.schedule.peak_max_shade = 0.99;
    const BP::EffectiveKnobs knobs =
      BP::resolve_effective_knobs(cfg, 3, 0.1);
    expect(std::fabs(knobs.max_shade - 0.33) < 1e-9, "disabled schedule → root shade");
    expect(std::fabs(knobs.min_wr_ratio - 0.88) < 1e-9, "disabled schedule → root wr");
  }

  void
  test_margin_uses_schedule_shade_floor()
  {
    BP::Config cfg;
    cfg.default_mode = BP::Mode::Margin;
    cfg.default_percent = 100;
    cfg.max_shade = 0.30;
    cfg.schedule.enabled = true;
    cfg.schedule.peak_start_hour = 0;
    cfg.schedule.peak_end_hour = 9;
    cfg.schedule.peak_max_shade = 0.50;
    cfg.schedule.peak_min_wr_ratio = 0.50;
    cfg.schedule.offpeak_max_shade = 0.30;
    cfg.schedule.offpeak_min_wr_ratio = 0.85;

    BP::Input in;
    in.request_id = "req-sch-floor";
    in.source_id = "adr";
    in.auction_type = 1;
    in.bidfloor_cur = "RUB";
    in.bid_currency = "RUB";
    in.bidfloor = 1.0;
    in.original_price = 10.0;
    in.model_price = 1.0;
    in.local_hour = 7;

    const BP::Decision d = BP::evaluate(cfg, in, false);
    expect(d.change_price, "schedule peak allows deeper shade");
    expect(std::fabs(d.sent_price - 5.0) < 1e-9, "floor at original*(1-0.50)");
  }
}

int
main()
{
  try
  {
    test_empty_at_not_first_price();
    test_deal_keeps_price();
    test_disable_kills_log();
    test_percent_zero_no_log();
    test_source_percent_replaces_default();
    test_stable_bucket();
    test_percent_100_all_treated();
    test_at2_not_first_price();
    test_shadow_treated();
    test_margin_shades_below();
    test_margin_keeps_when_model_higher();
    test_margin_respects_max_shade();
    test_optimal_can_raise();
    test_recommend_deeper_shade_with_lower_min_wr_ratio();
    test_schedule_peak_knobs();
    test_schedule_catchup_lerp();
    test_schedule_disabled_uses_root();
    test_margin_uses_schedule_shade_floor();
    std::cout << "BidPriceTest: OK" << std::endl;
    return 0;
  }
  catch (const std::exception& ex)
  {
    std::cerr << "BidPriceTest FAILED: " << ex.what() << std::endl;
    return 1;
  }
}
