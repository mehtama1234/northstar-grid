#pragma once

// ============================================================================
// NorthStar-Grid v8.0.0 — Frozen External Physics Oracle (No Self-Grading)
// Independently verifies:
//   1. AI Data-Center Behind-the-Meter Microgrid & BESS Co-Optimization (v15):
//      - 24-hour nodal power balance:
//        |P_grid(t) + P_solar(t) + P_gas(t) + P_dis(t) - P_chg(t) - P_load(t)| < 1e-11 MW
//      - Exact BESS state-of-charge recurrence:
//        |E(t+1) - (E(t) + eta_c * P_chg(t) - P_dis(t) / eta_d)| < 1e-11 MWh
//      - SoC bounds, power bounds, zero simultaneous charge/discharge cheating,
//        cyclic end-of-day SoC E(24) >= E(0), and generator ramp-rate limits
//      - Exact total energy + prorated peak-demand cost & peak-grid-import match
//      - Strict improvement over naive grid-only baseline (>= 15% cost, >= 20% peak)
//   2. Grid-Forming (GFM) Virtual Synchronous Machine (VSM) Stability (v16):
//      - Independent fine-step reference RK4 integration of the coupled
//        synchronous-generator + inverter swing/VSM ODE system (< 1e-9 Hz match)
//      - Exact post-contingency frequency nadir >= 59.50 Hz and
//        |RoCoF| <= 1.0 Hz/s for GFM-VSM under a 15% generation trip
//      - Exact verification that pure Grid-Following (GFL) low-inertia control
//        violates frequency nadir (< 59.20 Hz)
//
// SHA-256 locked in oracle/ORACLE_V8.sha256. Zero external dependencies.
// ============================================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace northstar {

// ============================================================================
// Part A: AI Data-Center Microgrid & BESS Co-Optimization Structures (v15)
// ============================================================================

struct MicrogridBessProblem {
    std::string name = "AI-DC-100MW-Microgrid-BESS";
    int horizon_hours = 24;

    std::vector<double> P_load_mw;           // Size 24: AI DC hourly demand (MW)
    std::vector<double> P_solar_avail_mw;    // Size 24: Available Solar PV (MW)
    std::vector<double> tou_price_usd_mwh;   // Size 24: Grid TOU tariff ($/MWh)

    double demand_charge_usd_kw_month = 24.0; // Monthly peak demand charge ($/kW-month)
    double P_grid_max_mw = 120.0;             // Max grid import (MW)

    double P_gas_max_mw = 40.0;               // Behind-the-meter firm gas max (MW)
    double P_gas_init_mw = 15.0;              // Initial hour-0 gas output (MW)
    double R_gas_mw_hr = 15.0;                // Hourly ramp-rate limit (MW/hr)
    double gas_cost_usd_mwh = 85.0;           // Gas marginal cost ($/MWh)

    double E_cap_mwh = 200.0;                 // BESS nameplate energy capacity (MWh)
    double E_min_mwh = 20.0;                  // 10% min SoC (MWh)
    double E_max_mwh = 180.0;                 // 90% max SoC (MWh)
    double E_init_mwh = 100.0;                // 50% initial SoC (MWh)
    double P_chg_max_mw = 50.0;               // Max charge power (MW)
    double P_dis_max_mw = 50.0;               // Max discharge power (MW)
    double eta_c = 0.95;                      // Charging efficiency
    double eta_d = 0.95;                      // Discharging efficiency
    double bess_deg_usd_mwh = 2.0;            // Throughput degradation cost ($/MWh)
};

struct MicrogridBessSolution {
    std::vector<double> P_grid_mw;            // Size 24
    std::vector<double> P_solar_used_mw;      // Size 24
    std::vector<double> P_gas_mw;             // Size 24
    std::vector<double> P_chg_mw;             // Size 24
    std::vector<double> P_dis_mw;             // Size 24
    std::vector<double> E_soc_mwh;            // Size 25 (t = 0..24)

    double reported_energy_cost_usd = 0.0;
    double reported_demand_cost_usd = 0.0;
    double reported_total_cost_usd = 0.0;
    double reported_peak_grid_mw = 0.0;
    double runtime_ms = 0.0;
};

struct MicrogridBessOracleReport {
    bool valid_finite = false;
    bool power_balance_ok = false;
    bool soc_recurrence_ok = false;
    bool bounds_ok = false;
    bool no_simultaneous_chg_dis_ok = false;
    bool cyclic_soc_ok = false;
    bool ramp_limits_ok = false;
    bool cost_and_peak_exact_ok = false;
    bool beats_baseline_ok = false;
    bool all_ok = false;

    double max_power_balance_err_mw = 0.0;
    double max_soc_err_mwh = 0.0;
    double max_simultaneous_mw = 0.0;
    double max_ramp_violation_mw = 0.0;

    double naive_energy_cost_usd = 0.0;
    double naive_demand_cost_usd = 0.0;
    double naive_total_cost_usd = 0.0;
    double naive_peak_grid_mw = 0.0;

    double verified_energy_cost_usd = 0.0;
    double verified_demand_cost_usd = 0.0;
    double verified_total_cost_usd = 0.0;
    double verified_peak_grid_mw = 0.0;

    double cost_savings_pct = 0.0;
    double peak_reduction_pct = 0.0;
    double min_soc_mwh = 0.0;
    double max_soc_mwh = 0.0;
    double end_soc_mwh = 0.0;
};

// ============================================================================
// Part B: Grid-Forming (GFM) Virtual Synchronous Machine (VSM) Structures (v16)
// ============================================================================

struct GfmVsmSystem {
    std::string name = "IBR70-AIDC100MW-GFM-VSM";
    bool is_gfm = true;             // true = GFM-VSM, false = pure GFL (low inertia)

    double f0_hz = 60.0;            // Nominal grid frequency (Hz)
    double S_base_mva = 1000.0;     // System MVA base
    double ibr_share = 0.70;        // 70% Inverter-Based Resources
    double ai_load_mw = 100.0;      // AI Data-Center load component (MW)

    // Aggregated synchronous generator fleet (30% share, on system base)
    double H_sync_s = 1.2;          // Synchronous inertia constant (s)
    double D_load = 1.0;            // Load frequency damping (p.u./p.u.)
    double K_gov = 6.0;             // Synchronous governor droop gain (0.30 / 0.05)
    double T_gov_s = 2.0;           // Turbine-governor time constant (s)

    // Aggregated GFM-VSM inverter fleet (70% share, on system base; unused in GFL)
    double H_vsm_s = 5.0;           // Virtual synthetic inertia (s)
    double D_vsm = 25.0;            // Active-power frequency droop (p.u./p.u.)
    double T_vsm_s = 0.05;          // Fast VSM active-power control time constant (s)
    double K_sync_tie = 4.0;        // Inter-unit synchronizing power coefficient (p.u./rad)
    double D_tie = 1.5;             // Inter-unit synchronizing damping (p.u./p.u.)

    // Contingency & simulation window
    double trip_pu = 0.15;          // 15% sudden generation loss (p.u. on S_base)
    double t_trip_s = 0.5;          // Fault / trip onset time (s)
    double t_end_s = 10.0;          // Total simulation horizon (s)
};

struct GfmVsmTrajectory {
    double dt_sample_s = 0.01;      // Sample spacing (s)
    std::vector<double> t_s;
    std::vector<double> f_coi_hz;
    std::vector<double> f_sync_hz;
    std::vector<double> f_vsm_hz;
    std::vector<double> rocof_hz_s; // Instantaneous COI df/dt (Hz/s)

    double reported_f_nadir_hz = 0.0;
    double reported_t_nadir_s = 0.0;
    double reported_max_abs_rocof_hz_s = 0.0;
    double reported_f_final_hz = 0.0;
    double runtime_ms = 0.0;
};

struct GfmVsmOracleReport {
    bool valid_finite = false;
    bool trajectory_match_ok = false;
    bool metrics_match_ok = false;
    bool grid_code_nadir_ok = false;
    bool grid_code_rocof_ok = false;
    bool stable_settled_ok = false;
    bool gfl_collapse_verified = false;
    bool all_ok = false;

    double max_f_err_hz = 0.0;
    double max_rocof_err_hz_s = 0.0;
    double verified_f_nadir_hz = 0.0;
    double verified_t_nadir_s = 0.0;
    double verified_max_abs_rocof_hz_s = 0.0;
    double verified_f_final_hz = 0.0;
    double analytic_f_ss_hz = 0.0;
};

struct GfmVsGflComparisonReport {
    GfmVsmOracleReport gfl_report;
    GfmVsmOracleReport gfm_report;
    bool gfl_violates_nadir = false;
    bool gfm_meets_grid_code = false;
    bool all_ok = false;
};

namespace oracle_v8 {

static constexpr double PI = 3.14159265358979323846;

// ============================================================================
// Part A Verification: AI Data-Center Microgrid & BESS Co-Optimization (v15)
// ============================================================================

inline MicrogridBessOracleReport verify_microgrid_bess(
    const MicrogridBessProblem& prob,
    const MicrogridBessSolution& sol,
    double min_cost_savings_pct = 15.0,
    double min_peak_reduction_pct = 20.0) {
    MicrogridBessOracleReport rep;
    const int T = prob.horizon_hours;
    if (T <= 0 ||
        static_cast<int>(prob.P_load_mw.size()) != T ||
        static_cast<int>(prob.P_solar_avail_mw.size()) != T ||
        static_cast<int>(prob.tou_price_usd_mwh.size()) != T ||
        static_cast<int>(sol.P_grid_mw.size()) != T ||
        static_cast<int>(sol.P_solar_used_mw.size()) != T ||
        static_cast<int>(sol.P_gas_mw.size()) != T ||
        static_cast<int>(sol.P_chg_mw.size()) != T ||
        static_cast<int>(sol.P_dis_mw.size()) != T ||
        static_cast<int>(sol.E_soc_mwh.size()) != T + 1) {
        return rep;
    }

    if (prob.eta_c <= 0.0 || prob.eta_c > 1.0 ||
        prob.eta_d <= 0.0 || prob.eta_d > 1.0 ||
        !std::isfinite(sol.reported_energy_cost_usd) ||
        !std::isfinite(sol.reported_demand_cost_usd) ||
        !std::isfinite(sol.reported_total_cost_usd) ||
        !std::isfinite(sol.reported_peak_grid_mw)) {
        return rep;
    }

    rep.valid_finite = true;
    for (int t = 0; t < T; ++t) {
        if (!std::isfinite(sol.P_grid_mw[t]) ||
            !std::isfinite(sol.P_solar_used_mw[t]) ||
            !std::isfinite(sol.P_gas_mw[t]) ||
            !std::isfinite(sol.P_chg_mw[t]) ||
            !std::isfinite(sol.P_dis_mw[t]) ||
            !std::isfinite(sol.E_soc_mwh[t])) {
            rep.valid_finite = false;
            return rep;
        }
    }
    if (!std::isfinite(sol.E_soc_mwh[T])) {
        rep.valid_finite = false;
        return rep;
    }

    // Naive grid-only baseline (serving AI DC load directly from grid without
    // solar, gas, or BESS peak-shaving)
    const double daily_demand_rate_usd_mw = (prob.demand_charge_usd_kw_month / 30.0) * 1000.0;
    double naive_energy = 0.0;
    double naive_peak = 0.0;
    for (int t = 0; t < T; ++t) {
        naive_energy += prob.tou_price_usd_mwh[t] * prob.P_load_mw[t];
        naive_peak = std::max(naive_peak, prob.P_load_mw[t]);
    }
    rep.naive_energy_cost_usd = naive_energy;
    rep.naive_demand_cost_usd = daily_demand_rate_usd_mw * naive_peak;
    rep.naive_total_cost_usd = rep.naive_energy_cost_usd + rep.naive_demand_cost_usd;
    rep.naive_peak_grid_mw = naive_peak;

    // Independent constraint & cost audit
    constexpr double kTolPower = 1e-11;
    constexpr double kTolSoc = 1e-11;
    constexpr double kTolBound = 1e-11;

    bool pb_ok = true;
    bool soc_ok = true;
    bool bnd_ok = true;
    bool sim_ok = true;
    bool ramp_ok = true;

    const double init_soc_err = std::abs(sol.E_soc_mwh[0] - prob.E_init_mwh);
    rep.max_soc_err_mwh = init_soc_err;
    if (init_soc_err >= kTolSoc) soc_ok = false;

    double min_soc = sol.E_soc_mwh[0];
    double max_soc = sol.E_soc_mwh[0];
    if (sol.E_soc_mwh[0] < prob.E_min_mwh - kTolBound ||
        sol.E_soc_mwh[0] > prob.E_max_mwh + kTolBound) {
        bnd_ok = false;
    }

    double opt_energy = 0.0;
    double opt_peak = 0.0;

    for (int t = 0; t < T; ++t) {
        const double pg = sol.P_grid_mw[t];
        const double ps = sol.P_solar_used_mw[t];
        const double pgas = sol.P_gas_mw[t];
        const double pc = sol.P_chg_mw[t];
        const double pd = sol.P_dis_mw[t];

        // 1. Nodal power balance
        const double pb_err = std::abs(pg + ps + pgas + pd - pc - prob.P_load_mw[t]);
        rep.max_power_balance_err_mw = std::max(rep.max_power_balance_err_mw, pb_err);
        if (pb_err >= kTolPower) pb_ok = false;

        // 2. BESS SoC recurrence
        const double expected_next =
            sol.E_soc_mwh[t] + prob.eta_c * pc - pd / prob.eta_d;
        const double soc_err = std::abs(sol.E_soc_mwh[t + 1] - expected_next);
        rep.max_soc_err_mwh = std::max(rep.max_soc_err_mwh, soc_err);
        if (soc_err >= kTolSoc) soc_ok = false;

        // 3. Power & SoC bounds
        if (pg < -kTolBound || pg > prob.P_grid_max_mw + kTolBound ||
            ps < -kTolBound || ps > prob.P_solar_avail_mw[t] + kTolBound ||
            pgas < -kTolBound || pgas > prob.P_gas_max_mw + kTolBound ||
            pc < -kTolBound || pc > prob.P_chg_max_mw + kTolBound ||
            pd < -kTolBound || pd > prob.P_dis_max_mw + kTolBound ||
            sol.E_soc_mwh[t + 1] < prob.E_min_mwh - kTolBound ||
            sol.E_soc_mwh[t + 1] > prob.E_max_mwh + kTolBound) {
            bnd_ok = false;
        }
        min_soc = std::min(min_soc, sol.E_soc_mwh[t + 1]);
        max_soc = std::max(max_soc, sol.E_soc_mwh[t + 1]);

        // 4. Anti-cheating: no simultaneous BESS charge & discharge
        const double sim_mw = std::min(std::max(0.0, pc), std::max(0.0, pd));
        rep.max_simultaneous_mw = std::max(rep.max_simultaneous_mw, sim_mw);
        if (sim_mw > 1e-9 || (pc * pd) > 1e-12) {
            sim_ok = false;
        }

        // 5. Generator ramp-rate limit
        const double prev_gas = (t == 0) ? prob.P_gas_init_mw : sol.P_gas_mw[t - 1];
        const double ramp_delta = std::abs(pgas - prev_gas);
        if (ramp_delta > prob.R_gas_mw_hr + kTolBound) {
            ramp_ok = false;
            rep.max_ramp_violation_mw =
                std::max(rep.max_ramp_violation_mw, ramp_delta - prob.R_gas_mw_hr);
        }

        // 6. Exact cost & peak tracking
        opt_energy += prob.tou_price_usd_mwh[t] * pg +
                      prob.gas_cost_usd_mwh * pgas +
                      prob.bess_deg_usd_mwh * (pc + pd);
        opt_peak = std::max(opt_peak, pg);
    }

    rep.min_soc_mwh = min_soc;
    rep.max_soc_mwh = max_soc;
    rep.end_soc_mwh = sol.E_soc_mwh[T];

    rep.power_balance_ok = pb_ok;
    rep.soc_recurrence_ok = soc_ok;
    rep.bounds_ok = bnd_ok;
    rep.no_simultaneous_chg_dis_ok = sim_ok;
    rep.cyclic_soc_ok = (sol.E_soc_mwh[T] >= sol.E_soc_mwh[0] - kTolSoc);
    rep.ramp_limits_ok = ramp_ok;

    rep.verified_energy_cost_usd = opt_energy;
    rep.verified_demand_cost_usd = daily_demand_rate_usd_mw * opt_peak;
    rep.verified_total_cost_usd = rep.verified_energy_cost_usd + rep.verified_demand_cost_usd;
    rep.verified_peak_grid_mw = opt_peak;

    rep.cost_and_peak_exact_ok =
        (std::abs(sol.reported_energy_cost_usd - rep.verified_energy_cost_usd) < 1e-5) &&
        (std::abs(sol.reported_demand_cost_usd - rep.verified_demand_cost_usd) < 1e-5) &&
        (std::abs(sol.reported_total_cost_usd - rep.verified_total_cost_usd) < 1e-5) &&
        (std::abs(sol.reported_peak_grid_mw - rep.verified_peak_grid_mw) < 1e-9);

    rep.cost_savings_pct = (rep.naive_total_cost_usd > 0.0)
        ? 100.0 * (rep.naive_total_cost_usd - rep.verified_total_cost_usd) / rep.naive_total_cost_usd
        : 0.0;
    rep.peak_reduction_pct = (rep.naive_peak_grid_mw > 0.0)
        ? 100.0 * (rep.naive_peak_grid_mw - rep.verified_peak_grid_mw) / rep.naive_peak_grid_mw
        : 0.0;

    rep.beats_baseline_ok =
        (rep.cost_savings_pct >= min_cost_savings_pct) &&
        (rep.peak_reduction_pct >= min_peak_reduction_pct);

    rep.all_ok = rep.valid_finite &&
                 rep.power_balance_ok &&
                 rep.soc_recurrence_ok &&
                 rep.bounds_ok &&
                 rep.no_simultaneous_chg_dis_ok &&
                 rep.cyclic_soc_ok &&
                 rep.ramp_limits_ok &&
                 rep.cost_and_peak_exact_ok &&
                 rep.beats_baseline_ok;
    return rep;
}

// ============================================================================
// Part B Verification: GFM-VSM vs GFL Frequency-Stability ODE Oracle (v16)
// ============================================================================

// Coupled 6-state swing/VSM ODE state:
//   y[0] = delta_s (rad)   : Synchronous fleet rotor angle deviation
//   y[1] = df_s    (Hz)    : Synchronous fleet frequency deviation (f_s - f0)
//   y[2] = dP_m    (p.u.)  : Synchronous turbine-governor mechanical power delta
//   y[3] = delta_v (rad)   : GFM-VSM virtual rotor angle deviation
//   y[4] = df_v    (Hz)    : GFM-VSM virtual frequency deviation (f_v - f0)
//   y[5] = dP_v    (p.u.)  : GFM-VSM active-power droop output delta
inline std::array<double, 6> eval_gfm_vsm_rhs(const GfmVsmSystem& sys,
                                              const std::array<double, 6>& y,
                                              bool tripped) {
    const double f0 = sys.f0_hz;
    const double P_trip = tripped ? sys.trip_pu : 0.0;

    if (!sys.is_gfm) {
        // Pure Grid-Following (GFL): IBRs inject constant active power (0 inertia, 0 droop).
        // The 30% synchronous fleet (H_sync_s) absorbs the full disturbance.
        const double df_s = y[1];
        const double dP_m = y[2];
        const double d_delta_s = 2.0 * PI * df_s;
        const double d_df_s =
            (f0 / (2.0 * sys.H_sync_s)) * (dP_m - P_trip - sys.D_load * (df_s / f0));
        const double d_dP_m = (-dP_m - sys.K_gov * (df_s / f0)) / sys.T_gov_s;
        return {d_delta_s, d_df_s, d_dP_m, d_delta_s, d_df_s, 0.0};
    }

    // Grid-Forming Virtual Synchronous Machine (GFM-VSM):
    // Both synchronous fleet (H_sync_s) and GFM-VSM fleet (H_vsm_s, D_vsm)
    // act as voltage sources coupled via synchronizing tie K_sync_tie & D_tie.
    const double H_tot = sys.H_sync_s + sys.H_vsm_s;
    const double share_s = sys.H_sync_s / H_tot;
    const double share_v = sys.H_vsm_s / H_tot;

    const double delta_s = y[0];
    const double df_s    = y[1];
    const double dP_m    = y[2];
    const double delta_v = y[3];
    const double df_v    = y[4];
    const double dP_v    = y[5];

    const double p_tie = sys.K_sync_tie * std::sin(delta_s - delta_v) +
                         sys.D_tie * ((df_s - df_v) / f0);

    const double d_delta_s = 2.0 * PI * df_s;
    const double d_df_s = (f0 / (2.0 * sys.H_sync_s)) *
                          (dP_m - share_s * P_trip - share_s * sys.D_load * (df_s / f0) - p_tie);
    const double d_dP_m = (-dP_m - sys.K_gov * (df_s / f0)) / sys.T_gov_s;

    const double d_delta_v = 2.0 * PI * df_v;
    const double d_df_v = (f0 / (2.0 * sys.H_vsm_s)) *
                          (dP_v - share_v * P_trip - share_v * sys.D_load * (df_v / f0) + p_tie);
    const double d_dP_v = (-dP_v - sys.D_vsm * (df_v / f0)) / sys.T_vsm_s;

    return {d_delta_s, d_df_s, d_dP_m, d_delta_v, d_df_v, d_dP_v};
}

inline double compute_coi_freq_hz(const GfmVsmSystem& sys, const std::array<double, 6>& y) {
    if (!sys.is_gfm) return sys.f0_hz + y[1];
    const double H_tot = sys.H_sync_s + sys.H_vsm_s;
    return sys.f0_hz + (sys.H_sync_s * y[1] + sys.H_vsm_s * y[4]) / H_tot;
}

inline double compute_coi_rocof_hz_s(const GfmVsmSystem& sys,
                                     const std::array<double, 6>& y,
                                     bool tripped) {
    const auto dy = eval_gfm_vsm_rhs(sys, y, tripped);
    if (!sys.is_gfm) return dy[1];
    const double H_tot = sys.H_sync_s + sys.H_vsm_s;
    return (sys.H_sync_s * dy[1] + sys.H_vsm_s * dy[4]) / H_tot;
}

inline GfmVsmOracleReport verify_gfm_vsm_trajectory(const GfmVsmSystem& sys,
                                                    const GfmVsmTrajectory& traj) {
    GfmVsmOracleReport rep;
    if (sys.f0_hz <= 0.0 || sys.H_sync_s <= 0.0 || sys.T_gov_s <= 0.0 ||
        sys.t_end_s <= 0.0 || sys.t_trip_s < 0.0 || sys.t_trip_s >= sys.t_end_s ||
        traj.dt_sample_s <= 0.0) {
        return rep;
    }
    if (sys.is_gfm && (sys.H_vsm_s <= 0.0 || sys.T_vsm_s <= 0.0)) {
        return rep;
    }

    const int expected_pts = static_cast<int>(std::llround(sys.t_end_s / traj.dt_sample_s)) + 1;
    if (expected_pts < 10 ||
        static_cast<int>(traj.t_s.size()) != expected_pts ||
        static_cast<int>(traj.f_coi_hz.size()) != expected_pts ||
        static_cast<int>(traj.f_sync_hz.size()) != expected_pts ||
        static_cast<int>(traj.f_vsm_hz.size()) != expected_pts ||
        static_cast<int>(traj.rocof_hz_s.size()) != expected_pts) {
        return rep;
    }

    if (!std::isfinite(traj.reported_f_nadir_hz) ||
        !std::isfinite(traj.reported_t_nadir_s) ||
        !std::isfinite(traj.reported_max_abs_rocof_hz_s) ||
        !std::isfinite(traj.reported_f_final_hz)) {
        return rep;
    }
    for (int i = 0; i < expected_pts; ++i) {
        if (!std::isfinite(traj.t_s[i]) ||
            !std::isfinite(traj.f_coi_hz[i]) ||
            !std::isfinite(traj.f_sync_hz[i]) ||
            !std::isfinite(traj.f_vsm_hz[i]) ||
            !std::isfinite(traj.rocof_hz_s[i])) {
            return rep;
        }
    }
    rep.valid_finite = true;

    // Independent fine-step reference RK4 integration (dt_ref <= 0.00025 s)
    const int substeps = std::max(4, static_cast<int>(std::ceil(traj.dt_sample_s / 0.00025)));
    const double h = traj.dt_sample_s / static_cast<double>(substeps);

    std::array<double, 6> y = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    double max_f_err = 0.0;
    double max_rocof_err = 0.0;

    double ref_nadir = std::numeric_limits<double>::infinity();
    double ref_t_nadir = 0.0;
    double ref_max_abs_rocof = 0.0;

    auto record_and_compare = [&](int idx, double t_now) {
        const bool tripped_now = (t_now >= sys.t_trip_s - 1e-12);
        const double f_coi = compute_coi_freq_hz(sys, y);
        const double f_s   = sys.f0_hz + y[1];
        const double f_v   = sys.is_gfm ? (sys.f0_hz + y[4]) : f_s;
        const double rocof = compute_coi_rocof_hz_s(sys, y, tripped_now);

        const double t_err = std::abs(traj.t_s[idx] - t_now);
        if (t_err > 1e-9) {
            max_f_err = std::max(max_f_err, 1.0);
        }
        max_f_err = std::max(max_f_err, std::abs(traj.f_coi_hz[idx] - f_coi));
        max_f_err = std::max(max_f_err, std::abs(traj.f_sync_hz[idx] - f_s));
        max_f_err = std::max(max_f_err, std::abs(traj.f_vsm_hz[idx] - f_v));
        max_rocof_err = std::max(max_rocof_err, std::abs(traj.rocof_hz_s[idx] - rocof));

        if (f_coi < ref_nadir) {
            ref_nadir = f_coi;
            ref_t_nadir = t_now;
        }
        ref_max_abs_rocof = std::max(ref_max_abs_rocof, std::abs(rocof));
    };

    record_and_compare(0, 0.0);

    for (int i = 0; i < expected_pts - 1; ++i) {
        const double t_base = static_cast<double>(i) * traj.dt_sample_s;
        for (int s = 0; s < substeps; ++s) {
            const double t_sub = t_base + static_cast<double>(s) * h;
            const bool tripped_step = (t_sub + 0.5 * h >= sys.t_trip_s);

            const auto k1 = eval_gfm_vsm_rhs(sys, y, tripped_step);
            std::array<double, 6> y2{};
            for (int k = 0; k < 6; ++k) y2[k] = y[k] + 0.5 * h * k1[k];
            const auto k2 = eval_gfm_vsm_rhs(sys, y2, tripped_step);
            std::array<double, 6> y3{};
            for (int k = 0; k < 6; ++k) y3[k] = y[k] + 0.5 * h * k2[k];
            const auto k3 = eval_gfm_vsm_rhs(sys, y3, tripped_step);
            std::array<double, 6> y4{};
            for (int k = 0; k < 6; ++k) y4[k] = y[k] + h * k3[k];
            const auto k4 = eval_gfm_vsm_rhs(sys, y4, tripped_step);

            for (int k = 0; k < 6; ++k) {
                y[k] += (h / 6.0) * (k1[k] + 2.0 * k2[k] + 2.0 * k3[k] + k4[k]);
            }
        }
        record_and_compare(i + 1, static_cast<double>(i + 1) * traj.dt_sample_s);
    }

    const double ref_final = compute_coi_freq_hz(sys, y);
    const double ref_final_rocof = compute_coi_rocof_hz_s(sys, y, true);

    const double total_droop = sys.D_load + sys.K_gov + (sys.is_gfm ? sys.D_vsm : 0.0);
    rep.analytic_f_ss_hz = sys.f0_hz - sys.f0_hz * sys.trip_pu / total_droop;

    rep.max_f_err_hz = max_f_err;
    rep.max_rocof_err_hz_s = max_rocof_err;
    rep.verified_f_nadir_hz = ref_nadir;
    rep.verified_t_nadir_s = ref_t_nadir;
    rep.verified_max_abs_rocof_hz_s = ref_max_abs_rocof;
    rep.verified_f_final_hz = ref_final;

    rep.trajectory_match_ok = (max_f_err < 1e-9) && (max_rocof_err < 1e-7);
    rep.metrics_match_ok =
        (std::abs(traj.reported_f_nadir_hz - ref_nadir) < 1e-9) &&
        (std::abs(traj.reported_max_abs_rocof_hz_s - ref_max_abs_rocof) < 1e-7) &&
        (std::abs(traj.reported_f_final_hz - ref_final) < 1e-9);

    rep.grid_code_nadir_ok = (ref_nadir >= 59.50);
    rep.grid_code_rocof_ok = (ref_max_abs_rocof <= 1.0);
    rep.stable_settled_ok =
        (std::abs(ref_final - rep.analytic_f_ss_hz) < 0.02) &&
        (std::abs(ref_final_rocof) < 0.05);
    rep.gfl_collapse_verified = (!sys.is_gfm) && (ref_nadir < 59.20);

    if (sys.is_gfm) {
        rep.all_ok = rep.valid_finite &&
                     rep.trajectory_match_ok &&
                     rep.metrics_match_ok &&
                     rep.grid_code_nadir_ok &&
                     rep.grid_code_rocof_ok &&
                     rep.stable_settled_ok;
    } else {
        rep.all_ok = rep.valid_finite &&
                     rep.trajectory_match_ok &&
                     rep.metrics_match_ok &&
                     rep.gfl_collapse_verified;
    }
    return rep;
}

inline GfmVsGflComparisonReport verify_gfm_vs_gfl(const GfmVsmSystem& sys_gfl,
                                                  const GfmVsmTrajectory& traj_gfl,
                                                  const GfmVsmSystem& sys_gfm,
                                                  const GfmVsmTrajectory& traj_gfm) {
    GfmVsGflComparisonReport comp;
    comp.gfl_report = verify_gfm_vsm_trajectory(sys_gfl, traj_gfl);
    comp.gfm_report = verify_gfm_vsm_trajectory(sys_gfm, traj_gfm);
    comp.gfl_violates_nadir = (!sys_gfl.is_gfm) && comp.gfl_report.gfl_collapse_verified;
    comp.gfm_meets_grid_code = sys_gfm.is_gfm &&
                               comp.gfm_report.grid_code_nadir_ok &&
                               comp.gfm_report.grid_code_rocof_ok &&
                               comp.gfm_report.stable_settled_ok;
    comp.all_ok = comp.gfl_report.all_ok &&
                  comp.gfm_report.all_ok &&
                  comp.gfl_violates_nadir &&
                  comp.gfm_meets_grid_code;
    return comp;
}

} // namespace oracle_v8
} // namespace northstar
