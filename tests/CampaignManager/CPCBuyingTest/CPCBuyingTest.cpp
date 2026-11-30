/// @file CPCBuyingTest.cpp
/// Target CPC: adapt_cost commission parity + arbitrage guard + CPCOptimizer.
#include <iostream>
#include <stdexcept>
#include <string>

#include <CampaignSvcs/CampaignCommons/CPCBuying.hpp>
#include <CampaignSvcs/CampaignManager/CampaignConfig.hpp>

using namespace AdServer::CampaignSvcs;
using namespace AdServer::CampaignSvcs::AdInstances;

namespace
{
  void
  check(bool cond, const char* msg)
  {
    if (!cond)
    {
      throw std::runtime_error(msg);
    }
  }

  Account_var
  make_account(
    const RevenueDecimal& adv_commission,
    const RevenueDecimal& self_service = RevenueDecimal::ZERO,
    const RevenueDecimal& media_fee = RevenueDecimal::ZERO,
    bool agency_profit_by_pub = false)
  {
    Account_var acc(new AccountDef());
    acc->account_id = 1;
    acc->commision = adv_commission;
    acc->self_service_commission = self_service;
    acc->media_handling_fee = media_fee;
    acc->at_flags = agency_profit_by_pub ?
      AccountTypeFlags::AGENCY_PROFIT_BY_PUB_AMOUNT : 0;
    acc->status = 'A';
    acc->eval_status = 'A';
    acc->auction_rate = AR_NET;
    return acc;
  }

  void
  test_adapt_cost_commission_parity()
  {
    const RevenueDecimal target_cpc("1.00");
    const RevenueDecimal ccg_commission("0.10");
    const RevenueDecimal adv_commission("0.05");
    const RevenueDecimal self_service("0.02");

    Account_var acc = make_account(adv_commission, self_service);
    const RevenueDecimal net_cpc = acc->adapt_cost(target_cpc, ccg_commission);
    const RevenueDecimal net_cpm = acc->adapt_cost(
      RevenueDecimal("10.00"), ccg_commission);

    // Manual schema #1 cascade on CPC (media fee ignored in adapt_cost after
    // ccg — matches as-is CampaignConfig.hpp).
    RevenueDecimal expect = target_cpc;
    expect = RevenueDecimal::mul(
      expect, REVENUE_ONE - ccg_commission, Generics::DMR_FLOOR);
    expect = RevenueDecimal::mul(
      expect, REVENUE_ONE - adv_commission, Generics::DMR_FLOOR);
    expect = RevenueDecimal::div(expect, REVENUE_ONE + self_service);

    check(net_cpc == expect, "CPC adapt_cost must match commission cascade");

    RevenueDecimal expect_cpm("10.00");
    expect_cpm = RevenueDecimal::mul(
      expect_cpm, REVENUE_ONE - ccg_commission, Generics::DMR_FLOOR);
    expect_cpm = RevenueDecimal::mul(
      expect_cpm, REVENUE_ONE - adv_commission, Generics::DMR_FLOOR);
    expect_cpm = RevenueDecimal::div(expect_cpm, REVENUE_ONE + self_service);
    check(net_cpm == expect_cpm, "CPM adapt_cost cascade must match CPC semantics");

    // Zero commissions → identity
    Account_var plain = make_account(RevenueDecimal::ZERO);
    check(
      plain->adapt_cost(target_cpc, RevenueDecimal::ZERO) == target_cpc,
      "zero commissions must leave CPC unchanged");
  }

  void
  test_guard_uses_net_not_gross()
  {
    CPCBuyingConfig cfg = CPCBuyingConfig::defaults();
    cfg.enable_cpc_arbitrage_guard = true;
    cfg.ctr_safety_factor = RevenueDecimal("1.0");
    cfg.min_arbitrage_margin = RevenueDecimal("0.10");
    cfg.cpc_bid_cap_mode = CPCBuyingConfig::BidCapMode::REJECT;

    const RevenueDecimal gross_cpc("1.00");
    Account_var acc = make_account(RevenueDecimal("0.20")); // 20% adv
    const RevenueDecimal net_cpc =
      acc->adapt_cost(gross_cpc, RevenueDecimal::ZERO);

    // Win eCPM = 80 → win/imp = 0.0008; with margin 10% need exp_adv >= 0.00088
    // ctr=0.001 → gross path: 1.0*0.001=0.001 OK; net path: 0.8*0.001=0.0008 FAIL
    const RevenueDecimal ctr("0.001");
    const RevenueDecimal win_ecpm("80");
    const RevenueDecimal cost_coef = RevenueDecimal::ZERO;

    const CPCArbitrageSnapshot gross_snap = CPCBuying::evaluate(
      gross_cpc, ctr, win_ecpm, cost_coef, REVENUE_ONE, false, cfg);
    const CPCArbitrageSnapshot net_snap = CPCBuying::evaluate(
      net_cpc, ctr, win_ecpm, cost_coef, REVENUE_ONE, false, cfg);

    check(gross_snap.guard_ok, "gross CPC would incorrectly pass guard");
    check(!net_snap.guard_ok, "guard must fail on adapt_cost net CPC");

    const auto rejected = CPCBuying::apply_bid_decision(net_snap, cfg);
    check(!rejected.has_value(), "REJECT mode must drop failing bid");

    cfg.cpc_bid_cap_mode = CPCBuyingConfig::BidCapMode::CAP;
    const auto capped = CPCBuying::apply_bid_decision(net_snap, cfg);
    check(capped.has_value(), "CAP mode must return affordable eCPM");
    check(*capped <= net_snap.max_affordable_ecpm, "cap <= max_affordable");
  }

  void
  test_legacy_flags_off_ecpm()
  {
    CPCBuyingConfig cfg = CPCBuyingConfig::defaults();
    check(!cfg.target_cpc_active(), "defaults must keep Target CPC off");

    const RevenueDecimal net_cpc("0.5");
    const RevenueDecimal ctr("0.01");
    const CPCArbitrageSnapshot snap = CPCBuying::evaluate(
      net_cpc,
      ctr,
      RevenueDecimal("100"),
      RevenueDecimal::ZERO,
      REVENUE_ONE,
      false,
      cfg);

    const RevenueDecimal legacy = RevenueDecimal::mul(
      net_cpc,
      RevenueDecimal::mul(ctr, ECPM_FACTOR, Generics::DMR_FLOOR),
      Generics::DMR_FLOOR);
    check(snap.ecpm == legacy, "flags off: eCPM must equal legacy formula");
    check(snap.guard_ok, "flags off: guard must not reject");
  }

  void
  test_cpc_optimizer_catchup()
  {
    CPCBuyingConfig cfg = CPCBuyingConfig::defaults();
    cfg.enable_target_cpc_controller = true;
    cfg.cpc_controller_min_clicks = 2;
    cfg.min_arbitrage_margin = RevenueDecimal("0.10");
    cfg.cpc_controller_k_min = RevenueDecimal("0.4");
    cfg.cpc_controller_k_max = REVENUE_ONE;
    cfg.cpc_kill_band = RevenueDecimal("10.0"); // avoid pause in this case

    CPCOptimizer opt(cfg);
    CPCOptimizer::State state;
    const RevenueDecimal adv_net_cpc("1.00");

    // Two expensive wins then two clicks → realized eCPC high
    opt.on_impression_win(state, RevenueDecimal("1.50"));
    opt.on_impression_win(state, RevenueDecimal("1.50"));
    opt.on_click(state);
    opt.on_click(state);

    const CPCOptimizer::UpdateResult res = opt.update(state, adv_net_cpc);
    check(res.catchup_mode, "expensive eCPC must enable catch-up");
    check(
      res.controller_k == cfg.cpc_controller_k_min,
      "expensive eCPC must drop controller_k to min");
    check(
      res.target_ecpc_max == CPCBuying::target_ecpc_max(
        adv_net_cpc, cfg.min_arbitrage_margin),
      "target_ecpc_max must be net × (1 − margin)");
  }
}

int
main()
{
  try
  {
    test_adapt_cost_commission_parity();
    test_guard_uses_net_not_gross();
    test_legacy_flags_off_ecpm();
    test_cpc_optimizer_catchup();
    std::cout << "CPCBuyingTest: OK" << std::endl;
    return 0;
  }
  catch (const eh::Exception& ex)
  {
    std::cerr << "CPCBuyingTest FAILED: " << ex.what() << std::endl;
    return 1;
  }
  catch (const std::exception& ex)
  {
    std::cerr << "CPCBuyingTest FAILED: " << ex.what() << std::endl;
    return 1;
  }
}
