#pragma once

// ============================================================================
// NorthStar-Grid v9.0.0 — Frozen External Physics Oracle (No Self-Grading)
// Independently verifies:
//   1. IEEE Std 519 Multi-Harmonic Power-Quality & Shunt Filter Oracle (v17):
//      - Fundamental AC power-flow verification via frozen v1 oracle (< 1e-11)
//      - Independent construction of harmonic nodal admittance matrix Y(h*w)
//        for h in {5, 7, 11, 13} (skin-effect R*sqrt(h), inductive h*X,
//        capacitive h*B, generator subtransient Z_g(h), linear load damping,
//        and single-tuned LC / C-type damped shunt harmonic filters)
//      - Exact complex nodal residual ||Y_h V_h - I_h||_inf < 1e-12 for every h
//        in both unfiltered and filtered networks
//      - Independent bus THD_V = (100 / |V_1|) * sqrt(sum_{h>1} |V_h|^2)
//        matching solver-reported THD within 1e-9 % (rejects spoofed THD)
//      - Unfiltered AI-DC rectifier injection violates IEEE 519 (max THD > 5.0%)
//      - Filtered network brings every single bus strictly below 5.0% THD
//   2. Black-Start Cold-Load Restoration Sequence Oracle (v18):
//      - Independent step-by-step verification from total blackout (0 MW)
//        through K sequential energization steps:
//        * Monotonic energization (0 trips, monotonic MW load pickup)
//        * Black-start generator cranking power budget for every NBS unit
//        * BFS graph connectivity of energized subgraph from BS slack bus(es)
//        * Reduced energized-subgrid exact AC Kirchhoff residual < 1e-11 p.u.
//        * Voltage bounds [0.90, 1.10] p.u. at every energized bus
//        * Thermal line loading <= 100% and generator P/Q bounds at every step
//        * 100% critical load and full system load restored at step K
//
// SHA-256 locked in oracle/ORACLE_V9.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>
#include <string>
#include <vector>

namespace northstar {

// ============================================================================
// Part A: IEEE Std 519 Multi-Harmonic Power-Quality Structures (v17)
// ============================================================================

enum class HarmonicFilterType : int {
    SINGLE_TUNED = 1,
    C_TYPE = 2
};

struct HarmonicFilter {
    int bus = 0;                                        // 0-based bus index
    HarmonicFilterType type = HarmonicFilterType::SINGLE_TUNED;
    double q_mvar = 10.0;                               // Fundamental MVAr rating at V=1 p.u.
    double h_tuned = 5.0;                               // Tuning harmonic order (> 1.0)
    double q_factor = 50.0;                             // Quality / damping factor (> 0.5)
};

struct HarmonicCurrentSource {
    int bus = 0;                                        // 0-based bus index
    double nonlinear_mw = 0.0;                          // Nonlinear rectifier load (MW)
    std::vector<std::complex<double>> I_h_pu;           // Injected harmonic current per h (p.u.)
};

struct HarmonicProblem {
    std::string name = "IEEE-30-AI-DC-100MW-Harmonics";
    Grid base_grid;
    std::vector<int> harmonic_orders = {5, 7, 11, 13};
    double gen_xdpp_pu = 0.15;                          // Generator subtransient reactance (p.u.)
    double gen_rg_pu = 0.015;                           // Generator harmonic resistance (p.u.)
    std::vector<HarmonicCurrentSource> sources;
    double ieee519_thd_limit_pct = 5.0;
    double max_total_filter_mvar = 80.0;
};

struct HarmonicSolution {
    PowerFlowSolution pf_sol;
    std::vector<std::vector<std::complex<double>>> V_h_unfiltered; // [nh][nb]
    std::vector<HarmonicFilter> filters;
    std::vector<std::vector<std::complex<double>>> V_h_filtered;   // [nh][nb]

    std::vector<double> reported_thd_unfiltered_pct;               // [nb]
    std::vector<double> reported_thd_filtered_pct;                 // [nb]
    double reported_max_thd_unfiltered_pct = 0.0;
    double reported_max_thd_filtered_pct = 0.0;
    double reported_total_filter_mvar = 0.0;
    double runtime_ms = 0.0;
};

struct HarmonicOracleReport {
    bool valid_finite = false;
    bool fundamental_pf_ok = false;
    bool filter_specs_ok = false;
    bool unfiltered_kirchhoff_ok = false;
    bool filtered_kirchhoff_ok = false;
    bool thd_match_ok = false;
    bool unfiltered_violates_ieee519 = false;
    bool filtered_compliant_ieee519 = false;
    bool all_ok = false;

    double fundamental_pf_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_unfiltered_residual_pu = std::numeric_limits<double>::infinity();
    double max_filtered_residual_pu = std::numeric_limits<double>::infinity();
    double max_thd_report_err_pct = std::numeric_limits<double>::infinity();

    double verified_max_thd_unfiltered_pct = 0.0;
    int worst_bus_unfiltered = -1;
    double verified_max_thd_filtered_pct = 0.0;
    int worst_bus_filtered = -1;
    double verified_total_filter_mvar = 0.0;
    double thd_reduction_pct = 0.0;
    int buses_violating_unfiltered = 0;
    int buses_violating_filtered = 0;

    std::vector<double> verified_thd_unfiltered_pct;
    std::vector<double> verified_thd_filtered_pct;
    std::vector<double> unfiltered_residual_per_h;
    std::vector<double> filtered_residual_per_h;
};

// ============================================================================
// Part B: Black-Start Cold-Load Restoration Sequence Structures (v18)
// ============================================================================

struct BlackStartProblem {
    std::string name = "IEEE-30-BlackStart";
    Grid base_grid;
    std::vector<int> blackstart_gen_indices;            // Indices into base_grid.gens
    std::vector<double> cranking_power_mw;              // Per-gen cranking power (0 for BS units)
    std::vector<uint8_t> is_critical_bus;               // 1 if priority AI/hospital/substation load
    double v_min_restore_pu = 0.90;
    double v_max_restore_pu = 1.10;
    double max_thermal_loading_pct = 100.0;
    double ac_mismatch_tol_pu = 1e-11;
};

struct BlackStartStep {
    int step_index = 0;                                 // 1-based step index (1..K)
    std::string description;
    std::vector<uint8_t> bus_energized;                 // Size nb (0 or 1)
    std::vector<uint8_t> branch_energized;              // Size nl (0 or 1)
    std::vector<uint8_t> gen_online;                    // Size ng (0 or 1)
    std::vector<double> bus_load_mw;                    // Size nb (MW picked up)
    std::vector<double> bus_load_mvar;                  // Size nb (MVAr picked up)
    PowerFlowSolution pf_sol;                           // Full-size V/theta (0 if de-energized), Pg/Qg
};

struct BlackStartPlan {
    std::vector<BlackStartStep> steps;
    double runtime_ms = 0.0;
};

struct BlackStartStepReport {
    int step_index = 0;
    bool valid_finite = false;
    bool monotonic_ok = false;
    bool connected_ok = false;
    bool cranking_budget_ok = false;
    bool kirchhoff_ok = false;
    bool voltage_ok = false;
    bool thermal_ok = false;
    bool gen_bounds_ok = false;
    bool step_ok = false;

    int energized_buses = 0;
    int energized_branches = 0;
    int online_gens = 0;
    double restored_load_mw = 0.0;
    double restored_critical_mw = 0.0;
    double restored_load_pct = 0.0;
    double restored_critical_pct = 0.0;
    double cranking_required_mw = 0.0;
    double cranking_headroom_mw = 0.0;
    double max_mismatch_pu = std::numeric_limits<double>::infinity();
    double min_v_pu = std::numeric_limits<double>::infinity();
    double max_v_pu = 0.0;
    double max_line_loading_pct = 0.0;
};

struct BlackStartOracleReport {
    bool valid_finite = false;
    bool all_steps_monotonic = false;
    bool all_steps_connected = false;
    bool all_steps_cranking_ok = false;
    bool all_steps_kirchhoff_ok = false;
    bool all_steps_voltage_ok = false;
    bool all_steps_thermal_ok = false;
    bool all_steps_gen_bounds_ok = false;
    bool full_critical_restored = false;
    bool full_system_restored = false;
    bool all_ok = false;

    int num_steps = 0;
    int steps_passed = 0;
    int total_trips = 0;
    double worst_mismatch_pu = 0.0;
    double min_v_pu_across_steps = std::numeric_limits<double>::infinity();
    double max_v_pu_across_steps = 0.0;
    double max_line_loading_pct = 0.0;
    double total_critical_mw = 0.0;
    double total_load_mw = 0.0;
    double final_restored_critical_pct = 0.0;
    double final_restored_total_pct = 0.0;

    std::vector<BlackStartStepReport> step_reports;
};

namespace oracle_v9 {

// ============================================================================
// Part A Verification: IEEE Std 519 Multi-Harmonic & Filter Oracle (v17)
// ============================================================================

inline std::complex<double> filter_admittance_pu(const HarmonicFilter& f,
                                                 double h,
                                                 double base_mva) {
    const double xc = base_mva / f.q_mvar;
    const double ht = f.h_tuned;
    if (f.type == HarmonicFilterType::SINGLE_TUNED) {
        const double xl = xc / (ht * ht);
        const double r = (ht * xl) / f.q_factor;
        const std::complex<double> z(r, h * xl - xc / h);
        return std::complex<double>(1.0, 0.0) / z;
    } else {
        // C-type damped high-pass filter: zero fundamental loss (XL = XC2 at h=1)
        const double ht2 = ht * ht;
        const double xc1 = xc * (ht2 - 1.0) / ht2;
        const double xl = xc / ht2;
        const double xc2 = xl;
        const double r = f.q_factor * (xc1 / ht);
        const std::complex<double> z_lc(0.0, h * xl - xc2 / h);
        const std::complex<double> z_par = (std::complex<double>(r, 0.0) * z_lc) /
                                           (std::complex<double>(r, 0.0) + z_lc);
        const std::complex<double> z = std::complex<double>(0.0, -xc1 / h) + z_par;
        return std::complex<double>(1.0, 0.0) / z;
    }
}

inline void build_harmonic_ybus(const HarmonicProblem& prob,
                                int h_order,
                                const std::vector<HarmonicFilter>* filters,
                                std::vector<std::complex<double>>& Yh) {
    const auto& g = prob.base_grid;
    const int n = static_cast<int>(g.buses.size());
    const double h = static_cast<double>(h_order);
    const double sqrth = std::sqrt(h);

    Yh.assign(static_cast<size_t>(n) * static_cast<size_t>(n),
              std::complex<double>(0.0, 0.0));

    // 1. Bus shunts and linear parallel RL load damping
    for (int i = 0; i < n; ++i) {
        const double gs = g.buses[i].gs_mw / g.base_mva;
        const double bs = (g.buses[i].bs_mvar / g.base_mva) * h;
        const double g_load = std::max(0.0, g.buses[i].pd_mw) / g.base_mva;
        const double b_load = -std::max(0.0, g.buses[i].qd_mvar) / (g.base_mva * h);
        Yh[static_cast<size_t>(i) * n + i] += std::complex<double>(gs + g_load, bs + b_load);
    }

    // 2. Transmission branches with skin-effect resistance & frequency-scaled X, B
    for (const auto& br : g.branches) {
        if (!br.in_service) continue;
        const int f = br.from;
        const int t = br.to;
        if (f < 0 || f >= n || t < 0 || t >= n) continue;

        const std::complex<double> zh(br.r * sqrth, br.x * h);
        const std::complex<double> ys = std::complex<double>(1.0, 0.0) / zh;
        const std::complex<double> ysh(0.0, 0.5 * br.b * h);

        const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
        const std::complex<double> a = std::polar(tap_mag, br.shift_rad);
        const double a2 = tap_mag * tap_mag;

        const std::complex<double> yff = (ys + ysh) / a2;
        const std::complex<double> yft = -ys / std::conj(a);
        const std::complex<double> ytf = -ys / a;
        const std::complex<double> ytt = ys + ysh;

        Yh[static_cast<size_t>(f) * n + f] += yff;
        Yh[static_cast<size_t>(f) * n + t] += yft;
        Yh[static_cast<size_t>(t) * n + f] += ytf;
        Yh[static_cast<size_t>(t) * n + t] += ytt;
    }

    // 3. Synchronous generator subtransient harmonic admittance to ground
    const std::complex<double> zg(prob.gen_rg_pu * sqrth, prob.gen_xdpp_pu * h);
    const std::complex<double> yg = std::complex<double>(1.0, 0.0) / zg;
    for (const auto& gen : g.gens) {
        if (!gen.in_service) continue;
        if (gen.bus >= 0 && gen.bus < n) {
            Yh[static_cast<size_t>(gen.bus) * n + gen.bus] += yg;
        }
    }

    // 4. Optional shunt harmonic filters
    if (filters != nullptr) {
        for (const auto& flt : *filters) {
            if (flt.bus >= 0 && flt.bus < n && flt.q_mvar > 0.0) {
                Yh[static_cast<size_t>(flt.bus) * n + flt.bus] +=
                    filter_admittance_pu(flt, h, g.base_mva);
            }
        }
    }
}

inline HarmonicOracleReport verify_harmonic_thd(const HarmonicProblem& prob,
                                                const HarmonicSolution& sol) {
    HarmonicOracleReport rep;
    const int nb = static_cast<int>(prob.base_grid.buses.size());
    const int nh = static_cast<int>(prob.harmonic_orders.size());

    if (nb <= 0 || nh <= 0) return rep;
    if (static_cast<int>(sol.V_h_unfiltered.size()) != nh ||
        static_cast<int>(sol.V_h_filtered.size()) != nh ||
        static_cast<int>(sol.reported_thd_unfiltered_pct.size()) != nb ||
        static_cast<int>(sol.reported_thd_filtered_pct.size()) != nb) {
        return rep;
    }

    // 1. Finite check on all inputs
    for (int hi = 0; hi < nh; ++hi) {
        if (prob.harmonic_orders[hi] <= 1) return rep;
        if (static_cast<int>(sol.V_h_unfiltered[hi].size()) != nb ||
            static_cast<int>(sol.V_h_filtered[hi].size()) != nb) {
            return rep;
        }
        for (int i = 0; i < nb; ++i) {
            const auto vu = sol.V_h_unfiltered[hi][i];
            const auto vf = sol.V_h_filtered[hi][i];
            if (!std::isfinite(vu.real()) || !std::isfinite(vu.imag()) ||
                !std::isfinite(vf.real()) || !std::isfinite(vf.imag())) {
                return rep;
            }
        }
    }
    for (int i = 0; i < nb; ++i) {
        if (!std::isfinite(sol.reported_thd_unfiltered_pct[i]) ||
            !std::isfinite(sol.reported_thd_filtered_pct[i])) {
            return rep;
        }
    }
    if (!std::isfinite(sol.reported_max_thd_unfiltered_pct) ||
        !std::isfinite(sol.reported_max_thd_filtered_pct) ||
        !std::isfinite(sol.reported_total_filter_mvar)) {
        return rep;
    }
    rep.valid_finite = true;

    // 2. Verify fundamental AC power flow via frozen v1 oracle
    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = 1e-11;
    pf_opts.enforce_voltage_bounds = false;
    pf_opts.enforce_gen_bounds = false;
    pf_opts.enforce_thermal_limits = false;
    const auto pf_rep = oracle::verify(prob.base_grid, sol.pf_sol, pf_opts);
    rep.fundamental_pf_mismatch_pu = pf_rep.max_mismatch_pu;
    rep.fundamental_pf_ok = pf_rep.valid_finite && pf_rep.kirchhoff_ok;
    if (!rep.fundamental_pf_ok) return rep;

    // 3. Validate filter specs and MVAr budget
    double total_mvar = 0.0;
    bool f_ok = !sol.filters.empty();
    for (const auto& flt : sol.filters) {
        if (flt.bus < 0 || flt.bus >= nb ||
            !std::isfinite(flt.q_mvar) || flt.q_mvar <= 0.0 ||
            !std::isfinite(flt.h_tuned) || flt.h_tuned <= 1.05 ||
            !std::isfinite(flt.q_factor) || flt.q_factor <= 0.5 ||
            (flt.type != HarmonicFilterType::SINGLE_TUNED &&
             flt.type != HarmonicFilterType::C_TYPE)) {
            f_ok = false;
            break;
        }
        total_mvar += flt.q_mvar;
    }
    if (total_mvar > prob.max_total_filter_mvar + 1e-9) f_ok = false;
    if (std::abs(total_mvar - sol.reported_total_filter_mvar) > 1e-6) f_ok = false;
    rep.verified_total_filter_mvar = total_mvar;
    rep.filter_specs_ok = f_ok;

    // 4. Verify complex harmonic nodal balance ||Y_h V_h - I_h||_inf < 1e-12 for every h
    rep.unfiltered_residual_per_h.assign(nh, 0.0);
    rep.filtered_residual_per_h.assign(nh, 0.0);
    double max_res_u = 0.0;
    double max_res_f = 0.0;

    std::vector<std::complex<double>> Yh;
    for (int hi = 0; hi < nh; ++hi) {
        const int h = prob.harmonic_orders[hi];

        // Assemble harmonic injection vector I_h
        std::vector<std::complex<double>> Ih(nb, std::complex<double>(0.0, 0.0));
        for (const auto& src : prob.sources) {
            if (src.bus < 0 || src.bus >= nb ||
                static_cast<int>(src.I_h_pu.size()) != nh) {
                return rep;
            }
            Ih[src.bus] += src.I_h_pu[hi];
        }

        // Unfiltered Y_h * V_h - I_h
        build_harmonic_ybus(prob, h, nullptr, Yh);
        double res_u = 0.0;
        for (int i = 0; i < nb; ++i) {
            std::complex<double> acc(0.0, 0.0);
            const size_t row = static_cast<size_t>(i) * nb;
            for (int j = 0; j < nb; ++j) {
                acc += Yh[row + j] * sol.V_h_unfiltered[hi][j];
            }
            res_u = std::max(res_u, std::abs(acc - Ih[i]));
        }
        rep.unfiltered_residual_per_h[hi] = res_u;
        max_res_u = std::max(max_res_u, res_u);

        // Filtered Y_h * V_h - I_h
        build_harmonic_ybus(prob, h, &sol.filters, Yh);
        double res_f = 0.0;
        for (int i = 0; i < nb; ++i) {
            std::complex<double> acc(0.0, 0.0);
            const size_t row = static_cast<size_t>(i) * nb;
            for (int j = 0; j < nb; ++j) {
                acc += Yh[row + j] * sol.V_h_filtered[hi][j];
            }
            res_f = std::max(res_f, std::abs(acc - Ih[i]));
        }
        rep.filtered_residual_per_h[hi] = res_f;
        max_res_f = std::max(max_res_f, res_f);
    }

    rep.max_unfiltered_residual_pu = max_res_u;
    rep.max_filtered_residual_pu = max_res_f;
    rep.unfiltered_kirchhoff_ok = (max_res_u < 1e-12);
    rep.filtered_kirchhoff_ok = (max_res_f < 1e-12);

    // 5. Independently compute bus THD_V = (100 / |V_1|) * sqrt(sum |V_h|^2)
    rep.verified_thd_unfiltered_pct.assign(nb, 0.0);
    rep.verified_thd_filtered_pct.assign(nb, 0.0);

    double max_thd_u = 0.0;
    double max_thd_f = 0.0;
    int worst_u = -1;
    int worst_f = -1;
    int viol_u = 0;
    int viol_f = 0;
    double max_thd_err = 0.0;

    for (int i = 0; i < nb; ++i) {
        const double v1 = sol.pf_sol.V[i];
        double sum_u2 = 0.0;
        double sum_f2 = 0.0;
        for (int hi = 0; hi < nh; ++hi) {
            const double mu = std::abs(sol.V_h_unfiltered[hi][i]);
            const double mf = std::abs(sol.V_h_filtered[hi][i]);
            sum_u2 += mu * mu;
            sum_f2 += mf * mf;
        }
        const double thd_u = 100.0 * std::sqrt(sum_u2) / v1;
        const double thd_f = 100.0 * std::sqrt(sum_f2) / v1;
        rep.verified_thd_unfiltered_pct[i] = thd_u;
        rep.verified_thd_filtered_pct[i] = thd_f;

        max_thd_err = std::max(max_thd_err, std::abs(thd_u - sol.reported_thd_unfiltered_pct[i]));
        max_thd_err = std::max(max_thd_err, std::abs(thd_f - sol.reported_thd_filtered_pct[i]));

        if (thd_u > max_thd_u) {
            max_thd_u = thd_u;
            worst_u = i;
        }
        if (thd_f > max_thd_f) {
            max_thd_f = thd_f;
            worst_f = i;
        }
        if (thd_u >= prob.ieee519_thd_limit_pct) viol_u++;
        if (thd_f >= prob.ieee519_thd_limit_pct) viol_f++;
    }

    max_thd_err = std::max(max_thd_err, std::abs(max_thd_u - sol.reported_max_thd_unfiltered_pct));
    max_thd_err = std::max(max_thd_err, std::abs(max_thd_f - sol.reported_max_thd_filtered_pct));

    rep.verified_max_thd_unfiltered_pct = max_thd_u;
    rep.worst_bus_unfiltered = worst_u;
    rep.verified_max_thd_filtered_pct = max_thd_f;
    rep.worst_bus_filtered = worst_f;
    rep.buses_violating_unfiltered = viol_u;
    rep.buses_violating_filtered = viol_f;
    rep.max_thd_report_err_pct = max_thd_err;
    rep.thd_reduction_pct = (max_thd_u > 0.0) ? 100.0 * (1.0 - max_thd_f / max_thd_u) : 0.0;

    rep.thd_match_ok = (max_thd_err < 1e-9);
    rep.unfiltered_violates_ieee519 = (max_thd_u > prob.ieee519_thd_limit_pct);
    rep.filtered_compliant_ieee519 = (max_thd_f < prob.ieee519_thd_limit_pct && viol_f == 0);

    rep.all_ok = rep.valid_finite &&
                 rep.fundamental_pf_ok &&
                 rep.filter_specs_ok &&
                 rep.unfiltered_kirchhoff_ok &&
                 rep.filtered_kirchhoff_ok &&
                 rep.thd_match_ok &&
                 rep.unfiltered_violates_ieee519 &&
                 rep.filtered_compliant_ieee519;
    return rep;
}

// ============================================================================
// Part B Verification: Black-Start Cold-Load Restoration Oracle (v18)
// ============================================================================

inline BlackStartOracleReport verify_blackstart_restoration(
    const BlackStartProblem& prob,
    const BlackStartPlan& plan) {
    BlackStartOracleReport rep;
    const auto& base = prob.base_grid;
    const int nb = static_cast<int>(base.buses.size());
    const int nl = static_cast<int>(base.branches.size());
    const int ng = static_cast<int>(base.gens.size());
    const int K = static_cast<int>(plan.steps.size());

    if (nb <= 0 || ng <= 0 || K < 2 ||
        static_cast<int>(prob.cranking_power_mw.size()) != ng ||
        static_cast<int>(prob.is_critical_bus.size()) != nb ||
        prob.blackstart_gen_indices.empty()) {
        return rep;
    }

    // Mark black-start generators
    std::vector<uint8_t> is_bs_gen(ng, 0);
    for (int gi : prob.blackstart_gen_indices) {
        if (gi < 0 || gi >= ng) return rep;
        is_bs_gen[gi] = 1;
    }

    double total_load = 0.0;
    double total_crit = 0.0;
    for (int i = 0; i < nb; ++i) {
        total_load += base.buses[i].pd_mw;
        if (prob.is_critical_bus[i]) total_crit += base.buses[i].pd_mw;
    }
    rep.total_load_mw = total_load;
    rep.total_critical_mw = total_crit;
    rep.num_steps = K;
    rep.step_reports.resize(K);

    // Track previous step state (starts at total blackout = 0)
    std::vector<uint8_t> prev_bus(nb, 0);
    std::vector<uint8_t> prev_br(nl, 0);
    std::vector<uint8_t> prev_gen(ng, 0);
    std::vector<double> prev_load(nb, 0.0);
    double prev_total_load = 0.0;

    bool all_finite = true;
    bool all_mono = true;
    bool all_conn = true;
    bool all_crank = true;
    bool all_kirch = true;
    bool all_volt = true;
    bool all_therm = true;
    bool all_genb = true;
    int trips = 0;
    int passed = 0;

    for (int k = 0; k < K; ++k) {
        const auto& st = plan.steps[k];
        auto& sr = rep.step_reports[k];
        sr.step_index = st.step_index;

        // 1. Dimension & finite check
        if (static_cast<int>(st.bus_energized.size()) != nb ||
            static_cast<int>(st.branch_energized.size()) != nl ||
            static_cast<int>(st.gen_online.size()) != ng ||
            static_cast<int>(st.bus_load_mw.size()) != nb ||
            static_cast<int>(st.bus_load_mvar.size()) != nb ||
            static_cast<int>(st.pf_sol.V.size()) != nb ||
            static_cast<int>(st.pf_sol.theta.size()) != nb ||
            static_cast<int>(st.pf_sol.Pg_mw.size()) != ng ||
            static_cast<int>(st.pf_sol.Qg_mvar.size()) != ng) {
            all_finite = false;
            continue;
        }

        bool step_finite = true;
        for (int i = 0; i < nb; ++i) {
            if (!std::isfinite(st.bus_load_mw[i]) || !std::isfinite(st.bus_load_mvar[i]) ||
                !std::isfinite(st.pf_sol.V[i]) || !std::isfinite(st.pf_sol.theta[i])) {
                step_finite = false;
                break;
            }
        }
        for (int g = 0; g < ng && step_finite; ++g) {
            if (!std::isfinite(st.pf_sol.Pg_mw[g]) || !std::isfinite(st.pf_sol.Qg_mvar[g])) {
                step_finite = false;
                break;
            }
        }
        sr.valid_finite = step_finite;
        if (!step_finite) {
            all_finite = false;
            continue;
        }

        // 2. Monotonic energization & load pickup (zero trips)
        bool mono_ok = true;
        double step_load = 0.0;
        double step_crit = 0.0;
        int n_ebus = 0;
        int n_ebr = 0;
        int n_ogen = 0;

        for (int i = 0; i < nb; ++i) {
            if (prev_bus[i] && !st.bus_energized[i]) {
                mono_ok = false;
                trips++;
            }
            if (st.bus_energized[i]) n_ebus++;
            if (!st.bus_energized[i] &&
                (std::abs(st.bus_load_mw[i]) > 1e-12 || std::abs(st.bus_load_mvar[i]) > 1e-12)) {
                mono_ok = false;
            }
            if (st.bus_load_mw[i] < prev_load[i] - 1e-9 ||
                st.bus_load_mw[i] < -1e-12 ||
                st.bus_load_mw[i] > base.buses[i].pd_mw + 1e-6) {
                mono_ok = false;
            }
            step_load += st.bus_load_mw[i];
            if (prob.is_critical_bus[i]) step_crit += st.bus_load_mw[i];
        }
        if (step_load < prev_total_load - 1e-9) mono_ok = false;

        for (int l = 0; l < nl; ++l) {
            if (prev_br[l] && !st.branch_energized[l]) {
                mono_ok = false;
                trips++;
            }
            if (st.branch_energized[l]) n_ebr++;
        }
        for (int g = 0; g < ng; ++g) {
            if (prev_gen[g] && !st.gen_online[g]) {
                mono_ok = false;
                trips++;
            }
            if (st.gen_online[g]) n_ogen++;
        }

        sr.monotonic_ok = mono_ok;
        sr.energized_buses = n_ebus;
        sr.energized_branches = n_ebr;
        sr.online_gens = n_ogen;
        sr.restored_load_mw = step_load;
        sr.restored_critical_mw = step_crit;
        sr.restored_load_pct = (total_load > 0.0) ? (100.0 * step_load / total_load) : 100.0;
        sr.restored_critical_pct = (total_crit > 0.0) ? (100.0 * step_crit / total_crit) : 100.0;

        // 3. Graph connectivity of energized subgraph from BS generator bus(es)
        bool conn_ok = (n_ebus > 0 && n_ogen > 0);
        int bs_slack_bus = -1;
        for (int g = 0; g < ng; ++g) {
            if (st.gen_online[g]) {
                if (!st.bus_energized[base.gens[g].bus]) conn_ok = false;
                if (is_bs_gen[g] && bs_slack_bus < 0) bs_slack_bus = base.gens[g].bus;
            }
        }
        if (bs_slack_bus < 0) conn_ok = false;

        std::vector<std::vector<int>> adj(nb);
        for (int l = 0; l < nl; ++l) {
            if (!st.branch_energized[l]) continue;
            const int f = base.branches[l].from;
            const int t = base.branches[l].to;
            if (!st.bus_energized[f] || !st.bus_energized[t]) {
                conn_ok = false;
            } else {
                adj[f].push_back(t);
                adj[t].push_back(f);
            }
        }

        if (conn_ok) {
            std::vector<uint8_t> visited(nb, 0);
            std::queue<int> q;
            visited[bs_slack_bus] = 1;
            q.push(bs_slack_bus);
            int visited_cnt = 1;
            while (!q.empty()) {
                const int u = q.front();
                q.pop();
                for (int v : adj[u]) {
                    if (!visited[v] && st.bus_energized[v]) {
                        visited[v] = 1;
                        visited_cnt++;
                        q.push(v);
                    }
                }
            }
            if (visited_cnt != n_ebus) conn_ok = false;
        }
        sr.connected_ok = conn_ok;

        // 4. Black-start cranking power budget check
        // Newly started NBS units require cranking_power_mw from already-online units
        // (or BS units at step 1), and total online Pmax must cover load + cranking.
        double crank_req = 0.0;
        double prior_pmax = 0.0;
        double curr_pmax = 0.0;
        bool crank_ok = true;

        for (int g = 0; g < ng; ++g) {
            if (prev_gen[g]) prior_pmax += base.gens[g].p_max;
            if (st.gen_online[g]) curr_pmax += base.gens[g].p_max;
            if (st.gen_online[g] && !prev_gen[g] && !is_bs_gen[g]) {
                crank_req += prob.cranking_power_mw[g];
                // At step 1, NBS units can only be cranked if BS units are online with headroom
                if (k == 0) {
                    double bs_pmax = 0.0;
                    for (int bg : prob.blackstart_gen_indices) {
                        if (st.gen_online[bg]) bs_pmax += base.gens[bg].p_max;
                    }
                    if (bs_pmax < crank_req + 1e-6) crank_ok = false;
                }
            }
        }
        const double headroom = (k == 0)
                                    ? (curr_pmax - step_load)
                                    : (prior_pmax - prev_total_load);
        if (crank_req > 0.0) {
            if (k > 0 && headroom < crank_req - 1e-6) crank_ok = false;
            if (curr_pmax < step_load + crank_req - 1e-6) crank_ok = false;
        }
        if (curr_pmax < step_load - 1e-6) crank_ok = false;
        sr.cranking_required_mw = crank_req;
        sr.cranking_headroom_mw = headroom;
        sr.cranking_budget_ok = crank_ok;

        // 5. Build reduced energized subgrid and verify exact AC power flow via frozen v1 oracle
        if (conn_ok) {
            std::vector<int> old_to_new(nb, -1);
            Grid sub;
            sub.name = base.name + "_step_" + std::to_string(st.step_index);
            sub.base_mva = base.base_mva;

            PowerFlowSolution sub_sol;
            sub_sol.converged = true;

            for (int i = 0; i < nb; ++i) {
                if (!st.bus_energized[i]) continue;
                const int ni = static_cast<int>(sub.buses.size());
                old_to_new[i] = ni;
                Bus b = base.buses[i];
                b.id = ni;
                b.type = BusType::PQ;
                b.pd_mw = st.bus_load_mw[i];
                b.qd_mvar = st.bus_load_mvar[i];
                b.v_min = prob.v_min_restore_pu;
                b.v_max = prob.v_max_restore_pu;
                sub.buses.push_back(b);
                sub_sol.V.push_back(st.pf_sol.V[i]);
                sub_sol.theta.push_back(st.pf_sol.theta[i]);
            }

            for (int l = 0; l < nl; ++l) {
                if (!st.branch_energized[l]) continue;
                Branch br = base.branches[l];
                br.from = old_to_new[br.from];
                br.to = old_to_new[br.to];
                br.in_service = true;
                sub.branches.push_back(br);
            }

            for (int g = 0; g < ng; ++g) {
                if (!st.gen_online[g]) continue;
                Generator gen = base.gens[g];
                const int nbus = old_to_new[gen.bus];
                gen.bus = nbus;
                gen.in_service = true;
                // Black-start & synchronizing generators can operate down to 0 MW during restoration
                gen.p_min = 0.0;
                gen.pg_mw = st.pf_sol.Pg_mw[g];
                gen.qg_mvar = st.pf_sol.Qg_mvar[g];
                sub.gens.push_back(gen);
                sub_sol.Pg_mw.push_back(st.pf_sol.Pg_mw[g]);
                sub_sol.Qg_mvar.push_back(st.pf_sol.Qg_mvar[g]);

                if (base.gens[g].bus == bs_slack_bus && is_bs_gen[g]) {
                    sub.buses[nbus].type = BusType::SLACK;
                } else if (sub.buses[nbus].type != BusType::SLACK) {
                    sub.buses[nbus].type = BusType::PV;
                }
            }

            OracleOptions opts;
            opts.mismatch_tol_pu = prob.ac_mismatch_tol_pu;
            opts.enforce_voltage_bounds = true;
            opts.enforce_gen_bounds = true;
            opts.enforce_thermal_limits = true;
            opts.check_explicit_gen_dispatch = false;

            const auto orep = oracle::verify(sub, sub_sol, opts);
            sr.max_mismatch_pu = orep.max_mismatch_pu;
            sr.min_v_pu = orep.min_v_pu;
            sr.max_v_pu = orep.max_v_pu;
            sr.max_line_loading_pct = orep.max_line_loading_pct;
            sr.kirchhoff_ok = orep.valid_finite && orep.kirchhoff_ok;
            sr.voltage_ok = orep.voltage_ok;
            sr.thermal_ok = orep.thermal_ok &&
                            (orep.max_line_loading_pct <= prob.max_thermal_loading_pct + 1e-4);
            sr.gen_bounds_ok = orep.gen_bounds_ok;

            rep.worst_mismatch_pu = std::max(rep.worst_mismatch_pu, orep.max_mismatch_pu);
            rep.min_v_pu_across_steps = std::min(rep.min_v_pu_across_steps, orep.min_v_pu);
            rep.max_v_pu_across_steps = std::max(rep.max_v_pu_across_steps, orep.max_v_pu);
            rep.max_line_loading_pct = std::max(rep.max_line_loading_pct, orep.max_line_loading_pct);
        }

        sr.step_ok = sr.valid_finite &&
                     sr.monotonic_ok &&
                     sr.connected_ok &&
                     sr.cranking_budget_ok &&
                     sr.kirchhoff_ok &&
                     sr.voltage_ok &&
                     sr.thermal_ok &&
                     sr.gen_bounds_ok;

        all_mono = all_mono && sr.monotonic_ok;
        all_conn = all_conn && sr.connected_ok;
        all_crank = all_crank && sr.cranking_budget_ok;
        all_kirch = all_kirch && sr.kirchhoff_ok;
        all_volt = all_volt && sr.voltage_ok;
        all_therm = all_therm && sr.thermal_ok;
        all_genb = all_genb && sr.gen_bounds_ok;
        if (sr.step_ok) passed++;

        prev_bus = st.bus_energized;
        prev_br = st.branch_energized;
        prev_gen = st.gen_online;
        prev_load = st.bus_load_mw;
        prev_total_load = step_load;
    }

    const auto& last = rep.step_reports.back();
    rep.valid_finite = all_finite;
    rep.all_steps_monotonic = all_mono;
    rep.all_steps_connected = all_conn;
    rep.all_steps_cranking_ok = all_crank;
    rep.all_steps_kirchhoff_ok = all_kirch;
    rep.all_steps_voltage_ok = all_volt;
    rep.all_steps_thermal_ok = all_therm;
    rep.all_steps_gen_bounds_ok = all_genb;
    rep.steps_passed = passed;
    rep.total_trips = trips;
    rep.final_restored_critical_pct = last.restored_critical_pct;
    rep.final_restored_total_pct = last.restored_load_pct;
    rep.full_critical_restored = (last.restored_critical_pct >= 100.0 - 1e-6);
    rep.full_system_restored = (last.restored_load_pct >= 100.0 - 1e-6 &&
                                last.energized_buses == nb);

    rep.all_ok = rep.valid_finite &&
                 rep.all_steps_monotonic &&
                 rep.all_steps_connected &&
                 rep.all_steps_cranking_ok &&
                 rep.all_steps_kirchhoff_ok &&
                 rep.all_steps_voltage_ok &&
                 rep.all_steps_thermal_ok &&
                 rep.all_steps_gen_bounds_ok &&
                 rep.full_critical_restored &&
                 rep.full_system_restored &&
                 (rep.steps_passed == K) &&
                 (rep.total_trips == 0);
    return rep;
}

} // namespace oracle_v9
} // namespace northstar
