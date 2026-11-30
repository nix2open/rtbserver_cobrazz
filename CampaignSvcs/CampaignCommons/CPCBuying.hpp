#pragma once

#include <CampaignSvcs/CampaignCommons/CampaignTypes.hpp>

namespace AdServer::CampaignSvcs
{
  /**
   * Target CPC / CPC↔CPM arbitrage knobs (docs/CPC_BUYING_SPEC.md).
   * Defaults keep legacy Simple CPC bit-identical when both feature flags are off.
   */
  struct CPCBuyingConfig
  {
    enum class BidCapMode
    {
      REJECT,
      CAP
    };

    bool enable_cpc_arbitrage_guard = false;
    bool enable_target_cpc_controller = false;

    RevenueDecimal ctr_safety_factor;       // 0.85
    RevenueDecimal min_arbitrage_margin;   // 0.10
    BidCapMode cpc_bid_cap_mode = BidCapMode::REJECT;
    bool cpc_use_bidcost_low = true;
    Commons::Optional<RevenueDecimal> cpc_max_cpm_bid;

    bool cpc_expected_spend_reserve = true;
    unsigned long cpc_reserve_ttl_sec = 3600;

    RevenueDecimal cpc_ecpc_band;           // 0.05
    RevenueDecimal cpc_controller_k_min;   // 0.4
    RevenueDecimal cpc_controller_k_max;   // 1.0
    RevenueDecimal cpc_catchup_factor;     // 0.9
    RevenueDecimal cpc_explore_budget_share; // 0.10
    unsigned long cpc_controller_min_clicks = 10;
    RevenueDecimal cpc_kill_band;          // pause when eCPC >> target

    static CPCBuyingConfig defaults() noexcept;

    bool target_cpc_active() const noexcept
    {
      return enable_cpc_arbitrage_guard || enable_target_cpc_controller;
    }
  };

  struct CPCArbitrageSnapshot
  {
    RevenueDecimal ctr_safe = RevenueDecimal::ZERO;
    RevenueDecimal exp_adv_net = RevenueDecimal::ZERO;
    RevenueDecimal exp_ssp_cost = RevenueDecimal::ZERO;
    RevenueDecimal ecpm = RevenueDecimal::ZERO;
    RevenueDecimal max_affordable_ecpm = RevenueDecimal::ZERO;
    bool guard_ok = true;
    bool catchup_ok = true;
  };

  /**
   * Pure Target CPC bid-time helpers. Always consume net CPC from adapt_cost —
   * never raw target_cpc × (1 − margin).
   */
  namespace CPCBuying
  {
    RevenueDecimal
    safe_ctr(
      const RevenueDecimal& predicted_ctr,
      const RevenueDecimal& ctr_safety_factor)
      noexcept;

    RevenueDecimal
    expected_adv_net_per_imp(
      const RevenueDecimal& net_cpc,
      const RevenueDecimal& ctr_safe)
      noexcept;

    RevenueDecimal
    expected_ssp_cost_per_imp(
      const RevenueDecimal& predicted_win_ecpm,
      const RevenueDecimal& cost_coef)
      noexcept;

    RevenueDecimal
    target_ecpc_max(
      const RevenueDecimal& adv_net_cpc,
      const RevenueDecimal& min_arbitrage_margin)
      noexcept;

    bool
    guard_passes(
      const RevenueDecimal& exp_adv_net,
      const RevenueDecimal& exp_ssp_cost,
      const RevenueDecimal& min_arbitrage_margin)
      noexcept;

    bool
    catchup_passes(
      const RevenueDecimal& exp_ssp_cost,
      const RevenueDecimal& ctr_safe,
      const RevenueDecimal& target_ecpc_max_val,
      const RevenueDecimal& catchup_factor)
      noexcept;

    RevenueDecimal
    eval_ecpm(
      const RevenueDecimal& net_cpc,
      const RevenueDecimal& ctr_safe,
      const RevenueDecimal& controller_k)
      noexcept;

    RevenueDecimal
    max_affordable_ecpm(
      const RevenueDecimal& exp_adv_net,
      const RevenueDecimal& min_arbitrage_margin,
      const RevenueDecimal& cost_coef)
      noexcept;

    RevenueDecimal
    clamp_controller_k(
      const RevenueDecimal& k,
      const RevenueDecimal& k_min,
      const RevenueDecimal& k_max)
      noexcept;

    /**
     * Evaluate Target CPC bid-time inequality and eCPM.
     * net_cpc must already be adapt_cost(target_cpc, ccg_commission).
     * predicted_win_ecpm is in internal eCPM units (× ECPM_FACTOR).
     */
    CPCArbitrageSnapshot
    evaluate(
      const RevenueDecimal& net_cpc,
      const RevenueDecimal& predicted_ctr,
      const RevenueDecimal& predicted_win_ecpm,
      const RevenueDecimal& cost_coef,
      const RevenueDecimal& controller_k,
      bool catchup_mode,
      const CPCBuyingConfig& config)
      noexcept;

    /**
     * Apply BidCapMode: REJECT → empty optional when !guard_ok;
     * CAP → clamp eCPM to max_affordable when !guard_ok.
     */
    Commons::Optional<RevenueDecimal>
    apply_bid_decision(const CPCArbitrageSnapshot& snap, const CPCBuyingConfig& config)
      noexcept;
  }

  /**
   * Target CPC eCPC feedback controller (Billing-side). Computes controller_k
   * and catch-up mode from rolling SSP cost / clicks vs adapt_cost net CPC.
   */
  class CPCOptimizer
  {
  public:
    struct State
    {
      RevenueDecimal ssp_imp_cost_sum = RevenueDecimal::ZERO;
      unsigned long clicks = 0;
      RevenueDecimal controller_k = REVENUE_ONE;
      bool catchup_mode = false;
      bool paused = false;
    };

    struct UpdateResult
    {
      RevenueDecimal controller_k = REVENUE_ONE;
      bool catchup_mode = false;
      bool paused = false;
      RevenueDecimal realized_ecpc = RevenueDecimal::ZERO;
      RevenueDecimal target_ecpc_max = RevenueDecimal::ZERO;
      RevenueDecimal ecpc_error = RevenueDecimal::ZERO;
    };

    explicit CPCOptimizer(const CPCBuyingConfig& config) noexcept;

    UpdateResult
    update(
      State& state,
      const RevenueDecimal& adv_net_cpc)
      const noexcept;

    void
    on_impression_win(State& state, const RevenueDecimal& ssp_imp_cost)
      const noexcept;

    void
    on_click(State& state)
      const noexcept;

  private:
    CPCBuyingConfig config_;
  };
}
