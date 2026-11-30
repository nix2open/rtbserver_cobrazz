#include "CPCBuying.hpp"

#include <algorithm>

namespace AdServer::CampaignSvcs
{
  namespace
  {
    const RevenueDecimal EPS_CLICKS("0.00000001");
  }

  CPCBuyingConfig
  CPCBuyingConfig::defaults() noexcept
  {
    CPCBuyingConfig cfg;
    cfg.enable_cpc_arbitrage_guard = false;
    cfg.enable_target_cpc_controller = false;
    cfg.ctr_safety_factor = RevenueDecimal("0.85");
    cfg.min_arbitrage_margin = RevenueDecimal("0.10");
    cfg.cpc_bid_cap_mode = BidCapMode::REJECT;
    cfg.cpc_use_bidcost_low = true;
    cfg.cpc_expected_spend_reserve = true;
    cfg.cpc_reserve_ttl_sec = 3600;
    cfg.cpc_ecpc_band = RevenueDecimal("0.05");
    cfg.cpc_controller_k_min = RevenueDecimal("0.4");
    cfg.cpc_controller_k_max = REVENUE_ONE;
    cfg.cpc_catchup_factor = RevenueDecimal("0.9");
    cfg.cpc_explore_budget_share = RevenueDecimal("0.10");
    cfg.cpc_controller_min_clicks = 10;
    cfg.cpc_kill_band = RevenueDecimal("0.50");
    return cfg;
  }

  namespace CPCBuying
  {
    RevenueDecimal
    safe_ctr(
      const RevenueDecimal& predicted_ctr,
      const RevenueDecimal& ctr_safety_factor)
      noexcept
    {
      return RevenueDecimal::mul(
        predicted_ctr, ctr_safety_factor, Generics::DMR_FLOOR);
    }

    RevenueDecimal
    expected_adv_net_per_imp(
      const RevenueDecimal& net_cpc,
      const RevenueDecimal& ctr_safe)
      noexcept
    {
      return RevenueDecimal::mul(net_cpc, ctr_safe, Generics::DMR_FLOOR);
    }

    RevenueDecimal
    expected_ssp_cost_per_imp(
      const RevenueDecimal& predicted_win_ecpm,
      const RevenueDecimal& cost_coef)
      noexcept
    {
      const RevenueDecimal win_per_imp = RevenueDecimal::div(
        predicted_win_ecpm, ECPM_FACTOR, Generics::DDR_FLOOR);
      return RevenueDecimal::mul(
        win_per_imp, REVENUE_ONE + cost_coef, Generics::DMR_FLOOR);
    }

    RevenueDecimal
    target_ecpc_max(
      const RevenueDecimal& adv_net_cpc,
      const RevenueDecimal& min_arbitrage_margin)
      noexcept
    {
      return RevenueDecimal::mul(
        adv_net_cpc,
        REVENUE_ONE - min_arbitrage_margin,
        Generics::DMR_FLOOR);
    }

    bool
    guard_passes(
      const RevenueDecimal& exp_adv_net,
      const RevenueDecimal& exp_ssp_cost,
      const RevenueDecimal& min_arbitrage_margin)
      noexcept
    {
      const RevenueDecimal required = RevenueDecimal::mul(
        exp_ssp_cost,
        REVENUE_ONE + min_arbitrage_margin,
        Generics::DMR_CEIL);
      return exp_adv_net >= required;
    }

    bool
    catchup_passes(
      const RevenueDecimal& exp_ssp_cost,
      const RevenueDecimal& ctr_safe,
      const RevenueDecimal& target_ecpc_max_val,
      const RevenueDecimal& catchup_factor)
      noexcept
    {
      if (ctr_safe == RevenueDecimal::ZERO)
      {
        return false;
      }

      const RevenueDecimal cost_per_click = RevenueDecimal::div(
        exp_ssp_cost, ctr_safe, Generics::DDR_CEIL);
      const RevenueDecimal limit = RevenueDecimal::mul(
        target_ecpc_max_val, catchup_factor, Generics::DMR_FLOOR);
      return cost_per_click <= limit;
    }

    RevenueDecimal
    eval_ecpm(
      const RevenueDecimal& net_cpc,
      const RevenueDecimal& ctr_safe,
      const RevenueDecimal& controller_k)
      noexcept
    {
      return RevenueDecimal::mul(
        net_cpc,
        RevenueDecimal::mul(
          RevenueDecimal::mul(ctr_safe, ECPM_FACTOR, Generics::DMR_FLOOR),
          controller_k,
          Generics::DMR_FLOOR),
        Generics::DMR_FLOOR);
    }

    RevenueDecimal
    max_affordable_ecpm(
      const RevenueDecimal& exp_adv_net,
      const RevenueDecimal& min_arbitrage_margin,
      const RevenueDecimal& cost_coef)
      noexcept
    {
      // max win_per_imp s.t. exp_adv_net >= win*(1+coef)*(1+margin)
      const RevenueDecimal denom = RevenueDecimal::mul(
        REVENUE_ONE + cost_coef,
        REVENUE_ONE + min_arbitrage_margin,
        Generics::DMR_CEIL);
      if (denom == RevenueDecimal::ZERO)
      {
        return RevenueDecimal::ZERO;
      }

      const RevenueDecimal max_win = RevenueDecimal::div(
        exp_adv_net, denom, Generics::DDR_FLOOR);
      return RevenueDecimal::mul(max_win, ECPM_FACTOR, Generics::DMR_FLOOR);
    }

    RevenueDecimal
    clamp_controller_k(
      const RevenueDecimal& k,
      const RevenueDecimal& k_min,
      const RevenueDecimal& k_max)
      noexcept
    {
      if (k < k_min)
      {
        return k_min;
      }
      if (k > k_max)
      {
        return k_max;
      }
      return k;
    }

    CPCArbitrageSnapshot
    evaluate(
      const RevenueDecimal& net_cpc,
      const RevenueDecimal& predicted_ctr,
      const RevenueDecimal& predicted_win_ecpm,
      const RevenueDecimal& cost_coef,
      const RevenueDecimal& controller_k,
      bool catchup_mode,
      const CPCBuyingConfig& config)
      noexcept
    {
      CPCArbitrageSnapshot snap;
      snap.ctr_safe = config.enable_cpc_arbitrage_guard ?
        safe_ctr(predicted_ctr, config.ctr_safety_factor) :
        predicted_ctr;
      snap.exp_adv_net = expected_adv_net_per_imp(net_cpc, snap.ctr_safe);
      snap.exp_ssp_cost = expected_ssp_cost_per_imp(
        predicted_win_ecpm, cost_coef);
      snap.ecpm = eval_ecpm(net_cpc, snap.ctr_safe, controller_k);
      snap.max_affordable_ecpm = max_affordable_ecpm(
        snap.exp_adv_net, config.min_arbitrage_margin, cost_coef);

      if (config.enable_cpc_arbitrage_guard)
      {
        snap.guard_ok = guard_passes(
          snap.exp_adv_net, snap.exp_ssp_cost, config.min_arbitrage_margin);
      }

      if (config.enable_target_cpc_controller && catchup_mode)
      {
        const RevenueDecimal tecpc = target_ecpc_max(
          net_cpc, config.min_arbitrage_margin);
        snap.catchup_ok = catchup_passes(
          snap.exp_ssp_cost,
          snap.ctr_safe,
          tecpc,
          config.cpc_catchup_factor);
      }

      if (config.cpc_max_cpm_bid.has_value() &&
        snap.ecpm > *config.cpc_max_cpm_bid)
      {
        snap.ecpm = *config.cpc_max_cpm_bid;
      }

      return snap;
    }

    Commons::Optional<RevenueDecimal>
    apply_bid_decision(
      const CPCArbitrageSnapshot& snap,
      const CPCBuyingConfig& config)
      noexcept
    {
      if (!snap.catchup_ok)
      {
        return Commons::Optional<RevenueDecimal>();
      }

      if (snap.guard_ok)
      {
        return Commons::Optional<RevenueDecimal>(snap.ecpm);
      }

      if (!config.enable_cpc_arbitrage_guard)
      {
        return Commons::Optional<RevenueDecimal>(snap.ecpm);
      }

      if (config.cpc_bid_cap_mode == CPCBuyingConfig::BidCapMode::CAP)
      {
        return Commons::Optional<RevenueDecimal>(
          std::min(snap.ecpm, snap.max_affordable_ecpm));
      }

      return Commons::Optional<RevenueDecimal>();
    }
  }

  CPCOptimizer::CPCOptimizer(const CPCBuyingConfig& config) noexcept
    : config_(config)
  {}

  void
  CPCOptimizer::on_impression_win(
    State& state,
    const RevenueDecimal& ssp_imp_cost)
    const noexcept
  {
    state.ssp_imp_cost_sum += ssp_imp_cost;
  }

  void
  CPCOptimizer::on_click(State& state) const noexcept
  {
    ++state.clicks;
  }

  CPCOptimizer::UpdateResult
  CPCOptimizer::update(
    State& state,
    const RevenueDecimal& adv_net_cpc)
    const noexcept
  {
    UpdateResult result;
    result.target_ecpc_max = CPCBuying::target_ecpc_max(
      adv_net_cpc, config_.min_arbitrage_margin);

    const RevenueDecimal clicks_dec(false, state.clicks, 0);
    const RevenueDecimal denom = state.clicks > 0 ? clicks_dec : EPS_CLICKS;
    result.realized_ecpc = RevenueDecimal::div(
      state.ssp_imp_cost_sum, denom, Generics::DDR_FLOOR);
    result.ecpc_error = result.realized_ecpc - result.target_ecpc_max;

    if (!config_.enable_target_cpc_controller)
    {
      state.controller_k = REVENUE_ONE;
      state.catchup_mode = false;
      state.paused = false;
      result.controller_k = REVENUE_ONE;
      return result;
    }

    if (state.clicks < config_.cpc_controller_min_clicks)
    {
      state.controller_k = config_.cpc_controller_k_max;
      state.catchup_mode = false;
      result.controller_k = state.controller_k;
      result.catchup_mode = false;
      return result;
    }

    const RevenueDecimal kill_threshold = RevenueDecimal::mul(
      result.target_ecpc_max, config_.cpc_kill_band, Generics::DMR_CEIL);
    if (result.ecpc_error > kill_threshold)
    {
      state.paused = true;
      result.paused = true;
      state.catchup_mode = true;
      state.controller_k = config_.cpc_controller_k_min;
      result.controller_k = state.controller_k;
      result.catchup_mode = true;
      return result;
    }

    const RevenueDecimal under_band = RevenueDecimal::mul(
      result.target_ecpc_max, config_.cpc_ecpc_band, Generics::DMR_FLOOR);
    const RevenueDecimal under_threshold = RevenueDecimal::mul(
      under_band, NEGATIVE_REVENUE_ONE, Generics::DMR_FLOOR);

    if (result.ecpc_error > RevenueDecimal::ZERO)
    {
      state.controller_k = config_.cpc_controller_k_min;
      state.catchup_mode = true;
    }
    else if (result.ecpc_error < under_threshold)
    {
      // comfortably under target — restore k toward max
      state.controller_k = config_.cpc_controller_k_max;
      state.catchup_mode = false;
      state.paused = false;
    }
    else
    {
      // within band: keep current k, leave catch-up
      state.catchup_mode = false;
      state.paused = false;
    }

    state.controller_k = CPCBuying::clamp_controller_k(
      state.controller_k,
      config_.cpc_controller_k_min,
      config_.cpc_controller_k_max);

    result.controller_k = state.controller_k;
    result.catchup_mode = state.catchup_mode;
    result.paused = state.paused;
    return result;
  }
}
