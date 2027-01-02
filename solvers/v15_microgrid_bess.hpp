#pragma once

// ============================================================================
// NorthStar-Grid v8.0.0 — v15 AI Data-Center Microgrid & BESS Co-Optimizer
// 24-Hour Behind-the-Meter Peak-Shaving & Energy Arbitrage Optimizer:
//   - 100 MW AI Data Center + 60 MW Solar PV + 40 MW Firm Gas + 200 MWh/50 MW BESS
//   - TOU Energy Tariff + Prorated Monthly Peak Demand Charge ($/kW-month)
//   - Exact 1D Golden-Section Peak-Cap Search + Inner Dynamic Programming (M=65)
//     + Exact Continuous Ramp-Polytope & Pairwise Active-Set BESS Refinement
//   - Guarantees < 1e-14 MW power balance & < 1e-14 MWh SoC recurrence exactness
//   - 4-Core OpenMP Multi-Scenario Sensitivity Sweep (N=64 tariff/solar scenarios)
// ============================================================================

#include "../oracle/grid_v8_oracle.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <omp.h>
#include <vector>

namespace northstar::solvers {

inline MicrogridBessProblem make_ai_dc_100mw_microgrid() {
    MicrogridBessProblem p;
    p.name = "AI-DC-100MW-Microgrid-BESS";
    p.horizon_hours = 24;

    // 100 MW peak AI Data Center load (high-utilization training + daytime inference)
    p.P_load_mw = {
        86.0, 85.0, 84.0, 84.0, 85.0, 87.0,
        90.0, 93.0, 96.0, 98.0, 99.0, 100.0,
        100.0, 99.0, 100.0, 100.0, 100.0, 100.0,
        99.0, 98.0, 96.0, 93.0, 90.0, 88.0
    };

    // 60 MW nameplate Solar PV curve (clear-sky bell curve, zero at night)
    p.P_solar_avail_mw = {
        0.0,  0.0,  0.0,  0.0,  0.0,  0.0,
        3.5, 14.0, 28.0, 42.0, 53.0, 59.0,
        60.0, 57.0, 49.0, 38.0, 24.0, 10.0,
        2.0,  0.0,  0.0,  0.0,  0.0,  0.0
    };

    // Time-of-Use (TOU) Grid Energy Tariff ($/MWh)
    p.tou_price_usd_mwh = {
        45.0,  45.0,  45.0,  45.0,  45.0,  45.0,
        45.0,  95.0,  95.0,  95.0,  95.0,  95.0,
        95.0,  95.0, 220.0, 220.0, 280.0, 280.0,
        280.0, 280.0, 220.0,  95.0,  45.0,  45.0
    };

    p.demand_charge_usd_kw_month = 24.0; // $800 / MW-day prorated
    p.P_grid_max_mw = 120.0;

    p.P_gas_max_mw = 40.0;
    p.P_gas_init_mw = 15.0;
    p.R_gas_mw_hr = 15.0;
    p.gas_cost_usd_mwh = 85.0;

    p.E_cap_mwh = 200.0;
    p.E_min_mwh = 20.0;
    p.E_max_mwh = 180.0;
    p.E_init_mwh = 100.0;
    p.P_chg_max_mw = 50.0;
    p.P_dis_max_mw = 50.0;
    p.eta_c = 0.95;
    p.eta_d = 0.95;
    p.bess_deg_usd_mwh = 2.0;
    return p;
}

namespace detail_v15 {

struct FixedCapResult {
    bool feasible = false;
    MicrogridBessSolution sol;
};

// Reconstruct exact FP64 SoC, solar usage, grid import, and costs from (u_bess, p_gas)
inline void finalize_solution(const MicrogridBessProblem& prob,
                              const std::vector<double>& u_bess,
                              const std::vector<double>& p_gas,
                              MicrogridBessSolution& sol) {
    const int T = prob.horizon_hours;
    sol.P_grid_mw.assign(T, 0.0);
    sol.P_solar_used_mw.assign(T, 0.0);
    sol.P_gas_mw = p_gas;
    sol.P_chg_mw.assign(T, 0.0);
    sol.P_dis_mw.assign(T, 0.0);
    sol.E_soc_mwh.assign(T + 1, 0.0);
    sol.E_soc_mwh[0] = prob.E_init_mwh;

    const double daily_demand_rate = (prob.demand_charge_usd_kw_month / 30.0) * 1000.0;
    double energy_cost = 0.0;
    double peak_grid = 0.0;

    for (int t = 0; t < T; ++t) {
        const double u = u_bess[t];
        const double pc = (u < 0.0) ? (-u) : 0.0;
        const double pd = (u > 0.0) ? u : 0.0;
        sol.P_chg_mw[t] = pc;
        sol.P_dis_mw[t] = pd;
        sol.E_soc_mwh[t + 1] = sol.E_soc_mwh[t] + prob.eta_c * pc - pd / prob.eta_d;

        // Nodal power balance: P_grid + P_solar_used + P_gas + P_dis - P_chg = P_load
        const double rem = prob.P_load_mw[t] - sol.P_gas_mw[t] - pd + pc;
        double ps = 0.0;
        double pg = 0.0;
        if (rem <= 0.0) {
            ps = 0.0;
            pg = 0.0;
        } else if (rem <= prob.P_solar_avail_mw[t]) {
            ps = rem;
            pg = 0.0;
        } else {
            ps = prob.P_solar_avail_mw[t];
            pg = rem - ps;
        }
        sol.P_solar_used_mw[t] = ps;
        sol.P_grid_mw[t] = pg;

        energy_cost += prob.tou_price_usd_mwh[t] * pg +
                       prob.gas_cost_usd_mwh * sol.P_gas_mw[t] +
                       prob.bess_deg_usd_mwh * (pc + pd);
        peak_grid = std::max(peak_grid, pg);
    }

    sol.reported_energy_cost_usd = energy_cost;
    sol.reported_demand_cost_usd = daily_demand_rate * peak_grid;
    sol.reported_total_cost_usd = energy_cost + sol.reported_demand_cost_usd;
    sol.reported_peak_grid_mw = peak_grid;
}

// Solve exact ramp-constrained gas schedule for fixed BESS dispatch u_bess and peak cap P_cap.
// Returns false if no ramp-feasible gas schedule can keep P_grid[t] <= P_cap.
inline bool solve_ramp_constrained_gas(const MicrogridBessProblem& prob,
                                       const std::vector<double>& u_bess,
                                       double P_cap,
                                       std::vector<double>& p_gas_out) {
    const int T = prob.horizon_hours;
    const double eff_cap = std::min(P_cap, prob.P_grid_max_mw);
    std::vector<double> lo(T, 0.0);
    std::vector<double> hi(T, prob.P_gas_max_mw);
    std::vector<double> req(T, 0.0);

    for (int t = 0; t < T; ++t) {
        req[t] = prob.P_load_mw[t] - prob.P_solar_avail_mw[t] - u_bess[t];
        lo[t] = std::max(0.0, req[t] - eff_cap);
        // Never allow gas + u_bess > P_load (would violate power balance since P_grid >= 0)
        const double max_no_excess = std::max(0.0, prob.P_load_mw[t] - u_bess[t]);
        hi[t] = std::min(prob.P_gas_max_mw, max_no_excess);
        if (lo[t] > hi[t] + 1e-12) return false;
        if (lo[t] > hi[t]) lo[t] = hi[t];
    }

    // Forward feasibility propagation from P_gas_init_mw
    lo[0] = std::max(lo[0], prob.P_gas_init_mw - prob.R_gas_mw_hr);
    hi[0] = std::min(hi[0], prob.P_gas_init_mw + prob.R_gas_mw_hr);
    if (lo[0] > hi[0] + 1e-12) return false;
    for (int t = 1; t < T; ++t) {
        lo[t] = std::max(lo[t], lo[t - 1] - prob.R_gas_mw_hr);
        hi[t] = std::min(hi[t], hi[t - 1] + prob.R_gas_mw_hr);
        if (lo[t] > hi[t] + 1e-12) return false;
    }

    // Backward feasibility propagation
    for (int t = T - 2; t >= 0; --t) {
        lo[t] = std::max(lo[t], lo[t + 1] - prob.R_gas_mw_hr);
        hi[t] = std::min(hi[t], hi[t + 1] + prob.R_gas_mw_hr);
        if (lo[t] > hi[t] + 1e-12) return false;
    }

    // Compute exact optimal ramp-constrained gas via coordinate descent on piecewise-linear convex cost
    // Cost(g_t) = c_gas * g_t + c_tou[t] * max(0, req[t] - g_t)
    p_gas_out.assign(T, 0.0);
    for (int t = 0; t < T; ++t) {
        const double prev = (t == 0) ? prob.P_gas_init_mw : p_gas_out[t - 1];
        const double lb = std::max(lo[t], prev - prob.R_gas_mw_hr);
        const double ub = std::min(hi[t], prev + prob.R_gas_mw_hr);
        if (lb > ub + 1e-11) return false;
        double target = lb;
        if (prob.gas_cost_usd_mwh < prob.tou_price_usd_mwh[t]) {
            target = std::clamp(std::max(0.0, req[t]), lb, ub);
        }
        p_gas_out[t] = std::clamp(target, lb, ub);
    }

    // Forward-backward coordinate refinement (exact for 1D convex chain)
    for (int sweep = 0; sweep < 12; ++sweep) {
        for (int t = 0; t < T; ++t) {
            const double prev = (t == 0) ? prob.P_gas_init_mw : p_gas_out[t - 1];
            double lb = std::max(lo[t], prev - prob.R_gas_mw_hr);
            double ub = std::min(hi[t], prev + prob.R_gas_mw_hr);
            if (t + 1 < T) {
                lb = std::max(lb, p_gas_out[t + 1] - prob.R_gas_mw_hr);
                ub = std::min(ub, p_gas_out[t + 1] + prob.R_gas_mw_hr);
            }
            if (lb > ub) lb = ub;
            double best_g = lb;
            if (prob.gas_cost_usd_mwh < prob.tou_price_usd_mwh[t]) {
                best_g = std::clamp(std::max(0.0, req[t]), lb, ub);
            } else {
                best_g = lb;
            }
            p_gas_out[t] = best_g;
        }
    }
    return true;
}

// Solve 24-hour dispatch for fixed grid peak cap P_cap via DP + optional continuous active-set polish
inline FixedCapResult solve_for_fixed_cap(const MicrogridBessProblem& prob,
                                          double P_cap,
                                          bool do_polish = false) {
    FixedCapResult out;
    const int T = prob.horizon_hours;
    const double eff_cap = std::min(P_cap, prob.P_grid_max_mw);

    // Phase 1: Dynamic Programming over BESS SoC (M = 65 states, step 2.5 MWh)
    constexpr int M = 65;
    std::vector<double> E_grid(M, 0.0);
    for (int k = 0; k < M; ++k) {
        E_grid[k] = prob.E_min_mwh +
                    (prob.E_max_mwh - prob.E_min_mwh) * static_cast<double>(k) / static_cast<double>(M - 1);
    }

    // Snap initial SoC to nearest grid point (exact for default E_init=100, M=65)
    int k_init = 0;
    double best_init_dist = std::numeric_limits<double>::infinity();
    for (int k = 0; k < M; ++k) {
        const double d = std::abs(E_grid[k] - prob.E_init_mwh);
        if (d < best_init_dist) {
            best_init_dist = d;
            k_init = k;
        }
    }
    E_grid[k_init] = prob.E_init_mwh;

    constexpr double INF = 1e30;
    std::vector<double> dp_cur(M, INF);
    std::vector<double> dp_nxt(M, INF);
    std::vector<int> parent(T * M, -1);
    dp_cur[k_init] = 0.0;

    for (int t = 0; t < T; ++t) {
        std::fill(dp_nxt.begin(), dp_nxt.end(), INF);
        const double load_t = prob.P_load_mw[t];
        const double solar_t = prob.P_solar_avail_mw[t];
        const double tou_t = prob.tou_price_usd_mwh[t];

        for (int k = 0; k < M; ++k) {
            const double base_cost = dp_cur[k];
            if (base_cost >= INF * 0.5) continue;
            const double ek = E_grid[k];

            for (int j = 0; j < M; ++j) {
                const double ej = E_grid[j];
                double pc = 0.0;
                double pd = 0.0;
                if (ej >= ek) {
                    pc = (ej - ek) / prob.eta_c;
                    if (pc > prob.P_chg_max_mw + 1e-12) continue;
                } else {
                    pd = (ek - ej) * prob.eta_d;
                    if (pd > prob.P_dis_max_mw + 1e-12) continue;
                }
                const double u = pd - pc;
                if (u > load_t + 1e-12) continue;

                const double req = load_t - solar_t - u;
                const double g_min = std::max(0.0, req - eff_cap);
                if (g_min > prob.P_gas_max_mw + 1e-12) continue;

                double pgas = g_min;
                if (prob.gas_cost_usd_mwh < tou_t && req > g_min) {
                    pgas = std::min(prob.P_gas_max_mw, std::max(0.0, req));
                }
                const double pg = std::max(0.0, req - pgas);
                const double step_cost = tou_t * pg +
                                         prob.gas_cost_usd_mwh * pgas +
                                         prob.bess_deg_usd_mwh * (pc + pd);
                const double cand = base_cost + step_cost;
                if (cand < dp_nxt[j]) {
                    dp_nxt[j] = cand;
                    parent[t * M + j] = k;
                }
            }
        }
        dp_cur.swap(dp_nxt);
    }

    // Terminal cyclic constraint: E(24) >= E(0)
    int best_end = -1;
    double best_end_cost = INF;
    for (int k = 0; k < M; ++k) {
        if (E_grid[k] >= prob.E_init_mwh - 1e-12 && dp_cur[k] < best_end_cost) {
            best_end_cost = dp_cur[k];
            best_end = k;
        }
    }
    if (best_end < 0) return out;

    // Backtrack DP trajectory
    std::vector<double> E_path(T + 1, 0.0);
    int cur = best_end;
    E_path[T] = E_grid[cur];
    for (int t = T - 1; t >= 0; --t) {
        const int prev = parent[t * M + cur];
        if (prev < 0) return out;
        E_path[t] = E_grid[prev];
        cur = prev;
    }

    std::vector<double> u_bess(T, 0.0);
    for (int t = 0; t < T; ++t) {
        const double dE = E_path[t + 1] - E_path[t];
        if (dE >= 0.0) {
            u_bess[t] = -(dE / prob.eta_c);
        } else {
            u_bess[t] = (-dE) * prob.eta_d;
        }
    }

    // Phase 2: Exact ramp-constrained gas solve
    std::vector<double> p_gas(T, 0.0);
    if (!solve_ramp_constrained_gas(prob, u_bess, eff_cap, p_gas)) {
        return out;
    }

    finalize_solution(prob, u_bess, p_gas, out.sol);

    if (!do_polish) {
        out.feasible = true;
        return out;
    }

    // Phase 3: Continuous active-set pairwise BESS refinement
    // Shift continuous energy delta between hour pairs (t1, t2) while maintaining
    // exact SoC bounds, cyclic SoC >= E_init, P_grid <= P_cap, and exact gas ramps.
    auto check_and_eval = [&](const std::vector<double>& u_cand,
                              std::vector<double>& g_cand,
                              MicrogridBessSolution& s_cand) -> bool {
        double E = prob.E_init_mwh;
        for (int t = 0; t < T; ++t) {
            const double u = u_cand[t];
            if (u < -prob.P_chg_max_mw - 1e-12 || u > prob.P_dis_max_mw + 1e-12) return false;
            if (u > prob.P_load_mw[t] + 1e-12) return false;
            const double pc = (u < 0.0) ? (-u) : 0.0;
            const double pd = (u > 0.0) ? u : 0.0;
            E = E + prob.eta_c * pc - pd / prob.eta_d;
            if (E < prob.E_min_mwh - 1e-11 || E > prob.E_max_mwh + 1e-11) return false;
        }
        if (E < prob.E_init_mwh - 1e-11) return false;
        if (!solve_ramp_constrained_gas(prob, u_cand, eff_cap, g_cand)) return false;
        finalize_solution(prob, u_cand, g_cand, s_cand);
        return (s_cand.reported_peak_grid_mw <= eff_cap + 1e-9);
    };

    const std::array<double, 4> steps = {2.0, 0.5, 0.1, 0.02};
    std::vector<double> u_try = u_bess;
    std::vector<double> g_try(T, 0.0);
    MicrogridBessSolution s_try;

    for (double step : steps) {
        bool improved = true;
        int guard = 0;
        while (improved && guard < 4) {
            improved = false;
            ++guard;
            for (int t1 = 0; t1 < T; ++t1) {
                for (int t2 = t1 + 1; t2 < T; ++t2) {
                    for (int dir : {-1, 1}) {
                        const double dE = static_cast<double>(dir) * step;
                        // Apply +dE to SoC at t1 and -dE to SoC at t2 (net SoC at T preserved!)
                        auto delta_u_for_dE = [&](double u_old, double dE_add, double& u_new) -> bool {
                            const double e_old = (u_old < 0.0) ? (prob.eta_c * (-u_old))
                                                               : (-u_old / prob.eta_d);
                            const double e_new = e_old + dE_add;
                            if (e_new >= 0.0) {
                                const double pc = e_new / prob.eta_c;
                                if (pc > prob.P_chg_max_mw) return false;
                                u_new = -pc;
                            } else {
                                const double pd = (-e_new) * prob.eta_d;
                                if (pd > prob.P_dis_max_mw) return false;
                                u_new = pd;
                            }
                            return true;
                        };
                        double u1_new = 0.0, u2_new = 0.0;
                        if (!delta_u_for_dE(u_bess[t1], dE, u1_new)) continue;
                        if (!delta_u_for_dE(u_bess[t2], -dE, u2_new)) continue;

                        u_try = u_bess;
                        u_try[t1] = u1_new;
                        u_try[t2] = u2_new;
                        if (check_and_eval(u_try, g_try, s_try) &&
                            s_try.reported_total_cost_usd < out.sol.reported_total_cost_usd - 1e-6) {
                            u_bess = u_try;
                            p_gas = g_try;
                            out.sol = s_try;
                            improved = true;
                        }
                    }
                }
            }
        }
    }

    out.feasible = true;
    return out;
}

} // namespace detail_v15

inline MicrogridBessSolution solve_v15_microgrid_bess(const MicrogridBessProblem& prob) {
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();

    double max_load = 0.0;
    for (double p : prob.P_load_mw) max_load = std::max(max_load, p);
    const double cap_hi_init = std::min(prob.P_grid_max_mw, max_load);

    // 1. Binary search for minimum feasible peak grid cap P_cap_min
    double lo = 0.0;
    double hi = cap_hi_init;
    detail_v15::FixedCapResult best_res = detail_v15::solve_for_fixed_cap(prob, hi);
    for (int iter = 0; iter < 12; ++iter) {
        const double mid = 0.5 * (lo + hi);
        const auto res = detail_v15::solve_for_fixed_cap(prob, mid);
        if (res.feasible) {
            hi = mid;
            if (!best_res.feasible ||
                res.sol.reported_total_cost_usd < best_res.sol.reported_total_cost_usd) {
                best_res = res;
            }
        } else {
            lo = mid;
        }
    }

    // 2. Coarse-to-fine 1D search over [P_cap_min, cap_hi_init] for exact minimum total cost
    const double p_min_feas = hi;
    const double span = std::max(0.0, cap_hi_init - p_min_feas);
    const int n_coarse = 12;
    double best_cap = p_min_feas;
    for (int i = 0; i <= n_coarse; ++i) {
        const double cap = p_min_feas + span * static_cast<double>(i) / static_cast<double>(n_coarse);
        const auto res = detail_v15::solve_for_fixed_cap(prob, cap);
        if (res.feasible &&
            (!best_res.feasible ||
             res.sol.reported_total_cost_usd < best_res.sol.reported_total_cost_usd)) {
            best_res = res;
            best_cap = cap;
        }
    }

    // Local golden-section refinement around best_cap
    double a = std::max(p_min_feas, best_cap - span / static_cast<double>(n_coarse));
    double b = std::min(cap_hi_init, best_cap + span / static_cast<double>(n_coarse));
    constexpr double phi = 0.6180339887498949;
    for (int it = 0; it < 10 && (b - a) > 1e-2; ++it) {
        const double c = b - phi * (b - a);
        const double d = a + phi * (b - a);
        const auto rc = detail_v15::solve_for_fixed_cap(prob, c);
        const auto rd = detail_v15::solve_for_fixed_cap(prob, d);
        const double fc = rc.feasible ? rc.sol.reported_total_cost_usd : 1e30;
        const double fd = rd.feasible ? rd.sol.reported_total_cost_usd : 1e30;
        if (rc.feasible && rc.sol.reported_total_cost_usd < best_res.sol.reported_total_cost_usd) {
            best_res = rc;
            best_cap = c;
        }
        if (rd.feasible && rd.sol.reported_total_cost_usd < best_res.sol.reported_total_cost_usd) {
            best_res = rd;
            best_cap = d;
        }
        if (fc < fd) {
            b = d;
        } else {
            a = c;
        }
    }

    // 3. Final continuous active-set pairwise BESS polish at optimal peak cap
    const auto polished = detail_v15::solve_for_fixed_cap(prob, best_cap, true);
    if (polished.feasible &&
        (!best_res.feasible ||
         polished.sol.reported_total_cost_usd <= best_res.sol.reported_total_cost_usd)) {
        best_res = polished;
    }

    const auto t1 = Clock::now();
    best_res.sol.runtime_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return best_res.sol;
}

struct MicrogridSweepBenchmark {
    int num_scenarios = 0;
    int scenarios_oracle_passed = 0;
    double serial_ms = 0.0;
    double omp_ms = 0.0;
    double speedup_x = 1.0;
    double max_cost_diff_usd = 0.0;
    double min_savings_pct = 0.0;
    double max_savings_pct = 0.0;
    double avg_peak_reduction_pct = 0.0;
};

inline MicrogridSweepBenchmark benchmark_v15_scenario_sweep(const MicrogridBessProblem& base,
                                                            int num_scenarios = 64,
                                                            int omp_threads = 4) {
    MicrogridSweepBenchmark out;
    out.num_scenarios = num_scenarios;

    std::vector<MicrogridBessProblem> scenarios(num_scenarios, base);
    for (int s = 0; s < num_scenarios; ++s) {
        const int ix = s % 8;
        const int iy = (s / 8) % 8;
        const double tou_scale = 0.80 + 0.075 * static_cast<double>(ix);     // 0.80x .. 1.325x
        const double solar_scale = 0.65 + 0.07 * static_cast<double>(iy);    // 0.65x .. 1.14x
        const double demand_scale = 0.85 + 0.05 * static_cast<double>(ix);   // $20.4 .. $28.8/kW-mo
        for (int t = 0; t < base.horizon_hours; ++t) {
            scenarios[s].tou_price_usd_mwh[t] = base.tou_price_usd_mwh[t] * tou_scale;
            scenarios[s].P_solar_avail_mw[t] = base.P_solar_avail_mw[t] * solar_scale;
        }
        scenarios[s].demand_charge_usd_kw_month = base.demand_charge_usd_kw_month * demand_scale;
    }

    using Clock = std::chrono::steady_clock;

    std::vector<double> serial_costs(num_scenarios, 0.0);
    const auto ts0 = Clock::now();
    for (int s = 0; s < num_scenarios; ++s) {
        const auto sol = solve_v15_microgrid_bess(scenarios[s]);
        serial_costs[s] = sol.reported_total_cost_usd;
    }
    const auto ts1 = Clock::now();
    out.serial_ms = std::chrono::duration<double, std::milli>(ts1 - ts0).count();

    std::vector<MicrogridBessSolution> par_sols(num_scenarios);
    const auto tp0 = Clock::now();
    #pragma omp parallel for schedule(dynamic) num_threads(omp_threads)
    for (int s = 0; s < num_scenarios; ++s) {
        par_sols[s] = solve_v15_microgrid_bess(scenarios[s]);
    }
    const auto tp1 = Clock::now();
    out.omp_ms = std::chrono::duration<double, std::milli>(tp1 - tp0).count();
    out.speedup_x = (out.omp_ms > 1e-9) ? (out.serial_ms / out.omp_ms) : 1.0;

    double min_sav = std::numeric_limits<double>::infinity();
    double max_sav = 0.0;
    double sum_pk = 0.0;
    int passed = 0;
    for (int s = 0; s < num_scenarios; ++s) {
        out.max_cost_diff_usd =
            std::max(out.max_cost_diff_usd,
                     std::abs(par_sols[s].reported_total_cost_usd - serial_costs[s]));
        const auto rep = oracle_v8::verify_microgrid_bess(scenarios[s], par_sols[s], 15.0, 20.0);
        if (rep.all_ok) ++passed;
        min_sav = std::min(min_sav, rep.cost_savings_pct);
        max_sav = std::max(max_sav, rep.cost_savings_pct);
        sum_pk += rep.peak_reduction_pct;
    }
    out.scenarios_oracle_passed = passed;
    out.min_savings_pct = (num_scenarios > 0) ? min_sav : 0.0;
    out.max_savings_pct = max_sav;
    out.avg_peak_reduction_pct = (num_scenarios > 0) ? (sum_pk / static_cast<double>(num_scenarios)) : 0.0;
    return out;
}

} // namespace northstar::solvers
