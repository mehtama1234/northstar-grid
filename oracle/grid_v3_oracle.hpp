#pragma once

// ============================================================================
// NorthStar-Grid v3.0.0 — Frozen External Physics & SCUC / N-1-1 Oracle
// Independent verifier for:
//   1. 24-Hour Security-Constrained Unit Commitment (SCUC):
//      - Min up-time & min down-time integer constraints
//      - Ramp-up & ramp-down rate limits (including startup/shutdown ramps)
//      - Generator P_min * u_i <= P_i <= P_max * u_i bounds
//      - Spinning reserve margin:
//          sum(u_i * P_max,i - P_i) + BESS_reserve >= max_online_unit + 10% renewable_forecast
//      - BESS SoC bounds, power/energy reserve headroom & round-trip conservation
//      - Exact AC Power Flow feasibility via frozen v1 oracle::verify (< 1e-8 p.u.)
//   2. N-1-1 Cascading Contingency Verifier:
//      - Exact Kirchhoff AC power flow (< 1e-8 p.u.) via frozen v1 oracle::verify
//      - Thermal limits (S_ij <= S_max) on all remaining active lines
//      - Exact accounting of initial outages, cascade-tripped lines, & shed load
//
// SHA-256 locked in oracle/ORACLE_V3.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace northstar {

// ----------------------------------------------------------------------------
// 1. 24-Hour SCUC Data Structures
// ----------------------------------------------------------------------------

struct SCUCUnitSpec {
    int gen_idx = 0;
    int min_up_hr = 2;
    int min_down_hr = 2;
    double ramp_up_mw_hr = 50.0;
    double ramp_down_mw_hr = 50.0;
    double startup_cost_usd = 250.0;
    double shutdown_cost_usd = 50.0;
    int init_status = 1;          // 0 or 1 before t = 0
    int init_hours_in_state = 4;  // consecutive hours in init_status before t = 0
    double init_pg_mw = 0.0;      // active output before t = 0
};

struct SCUCBessSpec {
    int bus = 0;
    double p_max_mw = 100.0;
    double e_max_mwh = 400.0;
    double soc_min_mwh = 40.0;
    double soc_max_mwh = 380.0;
    double soc_init_mwh = 200.0;
    double soc_final_min_mwh = 200.0;
    double eta_charge = 0.92;
    double eta_discharge = 0.92;
};

struct SCUCProblem {
    std::string name;
    Grid base_grid;
    int horizon_hours = 24;
    std::vector<SCUCUnitSpec> units;          // size == base_grid.gens.size()
    SCUCBessSpec bess;
    std::vector<Grid> hourly_grids;           // size == horizon_hours (load + renewables applied)
    std::vector<double> hourly_renewable_mw;  // size == horizon_hours (total wind + solar MW)
    double renewable_reserve_frac = 0.10;     // 10% renewable forecast reserve margin
};

struct SCUCHourState {
    std::vector<int> u;              // commitment status in {0, 1}
    std::vector<double> pg_mw;       // scheduled active power (MW)
    double bess_charge_mw = 0.0;     // >= 0
    double bess_discharge_mw = 0.0;  // >= 0
    double bess_soc_after_mwh = 0.0; // SoC at end of hour t
    double bess_reserve_mw = 0.0;    // spinning reserve provided by BESS
    PowerFlowSolution pf_sol;        // full AC power flow solution for hour t
};

struct SCUCSchedule {
    std::vector<SCUCHourState> hours;
};

struct SCUCOracleOptions {
    double mismatch_tol_pu = 1e-8;
    double gen_tol_mw = 1e-4;
    double ramp_tol_mw = 1e-3;
    double reserve_tol_mw = 1e-3;
    double energy_tol_mwh = 1e-3;
    bool enforce_voltage_bounds = true;
    bool enforce_thermal_limits = true;
    bool enforce_gen_bounds = true;
};

struct SCUCOracleReport {
    bool valid_inputs = false;
    bool min_up_down_ok = false;
    bool ramp_ok = false;
    bool gen_bounds_ok = false;
    bool reserve_ok = false;
    bool bess_ok = false;
    bool ac_pf_ok = false;
    bool all_ok = false;

    int hours_verified = 0;
    int min_up_violations = 0;
    int min_down_violations = 0;
    int ramp_violations = 0;
    int gen_bound_violations = 0;
    int reserve_violations = 0;
    int bess_violations = 0;
    int pf_violations = 0;

    double worst_mismatch_pu = 0.0;
    double min_reserve_margin_mw = std::numeric_limits<double>::infinity();
    double min_soc_mwh = std::numeric_limits<double>::infinity();
    double max_soc_mwh = 0.0;
    double final_soc_mwh = 0.0;

    double total_fuel_cost_usd = 0.0;
    double total_startup_cost_usd = 0.0;
    double total_shutdown_cost_usd = 0.0;
    double total_cost_usd = 0.0;

    std::vector<double> hourly_cost_usd;
    std::vector<double> hourly_reserve_req_mw;
    std::vector<double> hourly_reserve_avail_mw;
    std::vector<double> hourly_mismatch_pu;
};

// ----------------------------------------------------------------------------
// 2. N-1-1 Cascading Contingency Data Structures
// ----------------------------------------------------------------------------

struct CascadeOutageState {
    int initial_branch_1 = -1;
    int initial_branch_2 = -1;
    std::vector<int> tripped_branches;     // lines tripped during cascade (distinct from initial)
    std::vector<double> load_shed_mw;      // size == n (or empty => 0), MW shed at each bus
    std::vector<double> redispatch_pg_mw;  // optional size == ng emergency redispatch
    bool survived = false;
    PowerFlowSolution final_sol;
};

struct CascadeOracleOptions {
    double mismatch_tol_pu = 1e-8;
    double thermal_tol_mva = 1e-4;
    double gen_tol_mw = 1e-4;
    double shed_tol_mw = 1e-4;
    bool enforce_voltage_bounds = false;   // emergency N-1-1 allows wider voltage unless enabled
    bool enforce_gen_bounds = true;
    bool enforce_thermal_limits = true;
};

struct CascadeOracleReport {
    bool valid_inputs = false;
    bool accounting_ok = false;
    bool kirchhoff_ok = false;
    bool thermal_ok = false;
    bool voltage_ok = false;
    bool gen_bounds_ok = false;
    bool all_ok = false;

    int total_outaged_branches = 0;
    int cascade_tripped_count = 0;
    double total_load_shed_mw = 0.0;
    double load_shed_pct = 0.0;
    double max_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_line_loading_pct = 0.0;
    int thermal_violations = 0;
    OracleReport pf_report;
};

namespace oracle_v3 {

// Construct the exact hour-t Grid from SCUCProblem and SCUCHourState
inline Grid build_scuc_hour_grid(const SCUCProblem& prob, int t, const SCUCHourState& h) {
    Grid g = prob.hourly_grids[t];
    const int n = static_cast<int>(g.buses.size());
    const int ng = static_cast<int>(g.gens.size());

    // Apply BESS net load (+charge -discharge)
    if (prob.bess.bus >= 0 && prob.bess.bus < n) {
        g.buses[prob.bess.bus].pd_mw += (h.bess_charge_mw - h.bess_discharge_mw);
    }

    // Track whether each bus has at least one online generator
    std::vector<int> online_gen_count(n, 0);
    for (int i = 0; i < ng; ++i) {
        const bool on = (i < static_cast<int>(h.u.size()) && h.u[i] == 1);
        g.gens[i].in_service = on;
        g.gens[i].pg_mw = (on && i < static_cast<int>(h.pg_mw.size())) ? h.pg_mw[i] : 0.0;
        if (on && g.gens[i].bus >= 0 && g.gens[i].bus < n) {
            online_gen_count[g.gens[i].bus]++;
        }
    }

    // Any PV bus with zero online generators becomes PQ (cannot regulate voltage)
    for (int i = 0; i < n; ++i) {
        if (g.buses[i].type == BusType::PV && online_gen_count[i] == 0) {
            g.buses[i].type = BusType::PQ;
        }
    }
    return g;
}

// ----------------------------------------------------------------------------
// Verify 24-Hour SCUC Schedule Against All Physical, Integer & AC-PF Rules
// ----------------------------------------------------------------------------
inline SCUCOracleReport verify_scuc(const SCUCProblem& prob,
                                    const SCUCSchedule& sched,
                                    const SCUCOracleOptions& opts = SCUCOracleOptions{}) {
    SCUCOracleReport rep;
    const int T = prob.horizon_hours;
    const int n = static_cast<int>(prob.base_grid.buses.size());
    const int ng = static_cast<int>(prob.base_grid.gens.size());

    if (T <= 0 || n == 0 || ng == 0 ||
        static_cast<int>(prob.units.size()) != ng ||
        static_cast<int>(prob.hourly_grids.size()) != T ||
        static_cast<int>(prob.hourly_renewable_mw.size()) != T ||
        static_cast<int>(sched.hours.size()) != T ||
        prob.bess.bus < 0 || prob.bess.bus >= n ||
        prob.bess.eta_charge <= 0.0 || prob.bess.eta_charge > 1.0 ||
        prob.bess.eta_discharge <= 0.0 || prob.bess.eta_discharge > 1.0) {
        return rep;
    }

    // Locate slack bus
    int slack_bus = -1;
    for (int i = 0; i < n; ++i) {
        if (prob.base_grid.buses[i].type == BusType::SLACK) {
            slack_bus = i;
            break;
        }
    }
    if (slack_bus < 0) return rep;

    // Validate finite inputs & shapes across all hours
    for (int t = 0; t < T; ++t) {
        const auto& h = sched.hours[t];
        if (static_cast<int>(h.u.size()) != ng ||
            static_cast<int>(h.pg_mw.size()) != ng ||
            static_cast<int>(prob.hourly_grids[t].buses.size()) != n ||
            static_cast<int>(prob.hourly_grids[t].gens.size()) != ng) {
            return rep;
        }
        if (!std::isfinite(h.bess_charge_mw) || !std::isfinite(h.bess_discharge_mw) ||
            !std::isfinite(h.bess_soc_after_mwh) || !std::isfinite(h.bess_reserve_mw)) {
            return rep;
        }
        for (int g = 0; g < ng; ++g) {
            if ((h.u[g] != 0 && h.u[g] != 1) || !std::isfinite(h.pg_mw[g])) {
                return rep;
            }
        }
    }
    rep.valid_inputs = true;

    rep.hourly_cost_usd.assign(T, 0.0);
    rep.hourly_reserve_req_mw.assign(T, 0.0);
    rep.hourly_reserve_avail_mw.assign(T, 0.0);
    rep.hourly_mismatch_pu.assign(T, std::numeric_limits<double>::infinity());

    // Initialize unit commitment tracking state
    std::vector<int> prev_u(ng, 0);
    std::vector<int> run_hrs(ng, 0);
    std::vector<double> prev_pg(ng, 0.0);
    for (int g = 0; g < ng; ++g) {
        prev_u[g] = (prob.units[g].init_status != 0) ? 1 : 0;
        run_hrs[g] = std::max(1, prob.units[g].init_hours_in_state);
        prev_pg[g] = prev_u[g] ? prob.units[g].init_pg_mw : 0.0;
    }

    double soc_prev = prob.bess.soc_init_mwh;
    const double tol_mw = opts.gen_tol_mw;

    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = opts.mismatch_tol_pu;
    pf_opts.gen_tol_mw = opts.gen_tol_mw;
    pf_opts.enforce_voltage_bounds = opts.enforce_voltage_bounds;
    pf_opts.enforce_thermal_limits = opts.enforce_thermal_limits;
    pf_opts.enforce_gen_bounds = opts.enforce_gen_bounds;

    for (int t = 0; t < T; ++t) {
        const auto& h = sched.hours[t];

        // 1. Min up-time & min down-time integer constraints + startup/shutdown costs
        double hour_start_stop_cost = 0.0;
        bool slack_has_online_gen = false;
        for (int g = 0; g < ng; ++g) {
            const auto& us = prob.units[g];
            const int u_cur = h.u[g];
            if (u_cur == 1 && prob.base_grid.gens[g].bus == slack_bus) {
                slack_has_online_gen = true;
            }
            if (prev_u[g] == 1 && u_cur == 0) {
                if (run_hrs[g] < us.min_up_hr) {
                    rep.min_up_violations++;
                }
                rep.total_shutdown_cost_usd += us.shutdown_cost_usd;
                hour_start_stop_cost += us.shutdown_cost_usd;
                run_hrs[g] = 1;
            } else if (prev_u[g] == 0 && u_cur == 1) {
                if (run_hrs[g] < us.min_down_hr) {
                    rep.min_down_violations++;
                }
                rep.total_startup_cost_usd += us.startup_cost_usd;
                hour_start_stop_cost += us.startup_cost_usd;
                run_hrs[g] = 1;
            } else {
                run_hrs[g]++;
            }
        }

        // 2. BESS power bounds, mutual exclusivity, SoC conservation & bounds
        bool bess_hour_ok = true;
        if (h.bess_charge_mw < -tol_mw || h.bess_charge_mw > prob.bess.p_max_mw + tol_mw ||
            h.bess_discharge_mw < -tol_mw || h.bess_discharge_mw > prob.bess.p_max_mw + tol_mw ||
            h.bess_reserve_mw < -tol_mw) {
            bess_hour_ok = false;
        }
        if (h.bess_charge_mw > tol_mw && h.bess_discharge_mw > tol_mw) {
            bess_hour_ok = false;
        }
        const double soc_expected = soc_prev
            + prob.bess.eta_charge * h.bess_charge_mw
            - (h.bess_discharge_mw / prob.bess.eta_discharge);
        if (std::abs(h.bess_soc_after_mwh - soc_expected) > opts.energy_tol_mwh) {
            bess_hour_ok = false;
        }
        if (soc_expected < prob.bess.soc_min_mwh - opts.energy_tol_mwh ||
            soc_expected > prob.bess.soc_max_mwh + opts.energy_tol_mwh) {
            bess_hour_ok = false;
        }
        // BESS reserve must be backed by both inverter headroom and stored energy
        const double max_bess_p_res = prob.bess.p_max_mw - h.bess_discharge_mw;
        const double max_bess_e_res = std::max(0.0, (soc_expected - prob.bess.soc_min_mwh) * prob.bess.eta_discharge);
        if (h.bess_reserve_mw > std::min(max_bess_p_res, max_bess_e_res) + opts.reserve_tol_mw) {
            bess_hour_ok = false;
        }
        if (t == T - 1 && soc_expected < prob.bess.soc_final_min_mwh - opts.energy_tol_mwh) {
            bess_hour_ok = false;
        }
        if (!bess_hour_ok) {
            rep.bess_violations++;
        }
        rep.min_soc_mwh = std::min(rep.min_soc_mwh, soc_expected);
        rep.max_soc_mwh = std::max(rep.max_soc_mwh, soc_expected);
        soc_prev = soc_expected;

        // 3. Exact AC Power Flow verification via frozen v1 oracle::verify
        Grid g_t = build_scuc_hour_grid(prob, t, h);
        OracleReport pf_rep;
        bool hour_pf_ok = false;
        if (slack_has_online_gen) {
            pf_rep = oracle::verify(g_t, h.pf_sol, pf_opts);
            hour_pf_ok = pf_rep.all_ok;
            rep.hourly_mismatch_pu[t] = pf_rep.max_mismatch_pu;
            if (std::isfinite(pf_rep.max_mismatch_pu)) {
                rep.worst_mismatch_pu = std::max(rep.worst_mismatch_pu, pf_rep.max_mismatch_pu);
            } else {
                rep.worst_mismatch_pu = std::numeric_limits<double>::infinity();
            }
        }
        if (hour_pf_ok) {
            rep.hours_verified++;
        } else {
            rep.pf_violations++;
        }

        // 4. Generator P_min * u_i <= P_i <= P_max * u_i bounds & Ramp-up / Ramp-down
        double gen_spin_headroom = 0.0;
        double max_online_unit_mw = 0.0;
        std::vector<double> curr_pg(ng, 0.0);

        for (int g = 0; g < ng; ++g) {
            const auto& gen = prob.base_grid.gens[g];
            const auto& us = prob.units[g];
            const int u_cur = h.u[g];
            const double p_res = (static_cast<int>(pf_rep.resolved_Pg_mw.size()) == ng)
                                     ? pf_rep.resolved_Pg_mw[g]
                                     : h.pg_mw[g];
            curr_pg[g] = (u_cur == 1) ? p_res : 0.0;

            if (u_cur == 0) {
                if (std::abs(h.pg_mw[g]) > tol_mw || std::abs(p_res) > tol_mw) {
                    rep.gen_bound_violations++;
                }
            } else {
                if (p_res < gen.p_min - tol_mw || p_res > gen.p_max + tol_mw) {
                    rep.gen_bound_violations++;
                }
                // Non-slack scheduled output must match resolved output
                if (gen.bus != slack_bus && std::abs(h.pg_mw[g] - p_res) > tol_mw) {
                    rep.gen_bound_violations++;
                }
                gen_spin_headroom += std::max(0.0, gen.p_max - p_res);
                max_online_unit_mw = std::max(max_online_unit_mw, p_res);
            }

            // Ramp-up & ramp-down checks between t-1 and t
            if (prev_u[g] == 1 && u_cur == 1) {
                if (curr_pg[g] - prev_pg[g] > us.ramp_up_mw_hr + opts.ramp_tol_mw) {
                    rep.ramp_violations++;
                }
                if (prev_pg[g] - curr_pg[g] > us.ramp_down_mw_hr + opts.ramp_tol_mw) {
                    rep.ramp_violations++;
                }
            } else if (prev_u[g] == 0 && u_cur == 1) {
                const double start_lim = std::max(gen.p_min, us.ramp_up_mw_hr);
                if (curr_pg[g] > start_lim + opts.ramp_tol_mw) {
                    rep.ramp_violations++;
                }
            } else if (prev_u[g] == 1 && u_cur == 0) {
                const double shut_lim = std::max(gen.p_min, us.ramp_down_mw_hr);
                if (prev_pg[g] > shut_lim + opts.ramp_tol_mw) {
                    rep.ramp_violations++;
                }
            }

            prev_u[g] = u_cur;
            prev_pg[g] = curr_pg[g];
        }

        // 5. Spinning reserve margin:
        //    sum(u_i * P_max,i - P_i) + BESS_reserve >= max_online_unit + 10% renewable_forecast
        const double req_res = max_online_unit_mw
                             + prob.renewable_reserve_frac * std::max(0.0, prob.hourly_renewable_mw[t]);
        const double avail_res = gen_spin_headroom + h.bess_reserve_mw;
        rep.hourly_reserve_req_mw[t] = req_res;
        rep.hourly_reserve_avail_mw[t] = avail_res;
        rep.min_reserve_margin_mw = std::min(rep.min_reserve_margin_mw, avail_res - req_res);
        if (avail_res < req_res - opts.reserve_tol_mw) {
            rep.reserve_violations++;
        }

        // 6. Cost accumulation
        const double fuel_cost = pf_rep.valid_finite ? pf_rep.total_cost_per_hr : 0.0;
        rep.total_fuel_cost_usd += fuel_cost;
        rep.hourly_cost_usd[t] = fuel_cost + hour_start_stop_cost;
    }

    rep.final_soc_mwh = soc_prev;
    rep.total_cost_usd = rep.total_fuel_cost_usd + rep.total_startup_cost_usd + rep.total_shutdown_cost_usd;

    rep.min_up_down_ok = (rep.min_up_violations == 0 && rep.min_down_violations == 0);
    rep.ramp_ok = (rep.ramp_violations == 0);
    rep.gen_bounds_ok = (rep.gen_bound_violations == 0);
    rep.reserve_ok = (rep.reserve_violations == 0);
    rep.bess_ok = (rep.bess_violations == 0);
    rep.ac_pf_ok = (rep.pf_violations == 0 && rep.hours_verified == T);

    rep.all_ok = rep.valid_inputs && rep.min_up_down_ok && rep.ramp_ok &&
                 rep.gen_bounds_ok && rep.reserve_ok && rep.bess_ok && rep.ac_pf_ok;
    return rep;
}

// ----------------------------------------------------------------------------
// Verify N-1-1 Cascading Contingency Post-Cascade State
// ----------------------------------------------------------------------------
inline CascadeOracleReport verify_n11_cascade(const Grid& base_grid,
                                              const CascadeOutageState& state,
                                              const CascadeOracleOptions& opts = CascadeOracleOptions{}) {
    CascadeOracleReport rep;
    const int n = static_cast<int>(base_grid.buses.size());
    const int nl = static_cast<int>(base_grid.branches.size());
    const int ng = static_cast<int>(base_grid.gens.size());

    if (n == 0 || nl == 0 ||
        state.initial_branch_1 < 0 || state.initial_branch_1 >= nl ||
        state.initial_branch_2 < 0 || state.initial_branch_2 >= nl ||
        state.initial_branch_1 == state.initial_branch_2) {
        return rep;
    }
    if (!state.load_shed_mw.empty() && static_cast<int>(state.load_shed_mw.size()) != n) {
        return rep;
    }
    if (!state.redispatch_pg_mw.empty() && static_cast<int>(state.redispatch_pg_mw.size()) != ng) {
        return rep;
    }
    rep.valid_inputs = true;

    // Validate distinct branch accounting & build post-cascade Grid
    Grid post_grid = base_grid;
    std::vector<uint8_t> outaged(nl, 0);
    outaged[state.initial_branch_1] = 1;
    outaged[state.initial_branch_2] = 1;
    post_grid.branches[state.initial_branch_1].in_service = false;
    post_grid.branches[state.initial_branch_2].in_service = false;

    bool acct_ok = true;
    for (int br : state.tripped_branches) {
        if (br < 0 || br >= nl || outaged[br] != 0) {
            acct_ok = false;
            break;
        }
        outaged[br] = 1;
        post_grid.branches[br].in_service = false;
    }

    rep.cascade_tripped_count = static_cast<int>(state.tripped_branches.size());
    rep.total_outaged_branches = 2 + rep.cascade_tripped_count;

    // Validate & apply load shedding accounting
    double base_total_load = 0.0;
    double total_shed = 0.0;
    for (int i = 0; i < n; ++i) {
        base_total_load += std::max(0.0, base_grid.buses[i].pd_mw);
        const double shed = state.load_shed_mw.empty() ? 0.0 : state.load_shed_mw[i];
        if (!std::isfinite(shed) || shed < -opts.shed_tol_mw ||
            shed > std::max(0.0, base_grid.buses[i].pd_mw) + opts.shed_tol_mw) {
            acct_ok = false;
            continue;
        }
        const double clamped_shed = std::clamp(shed, 0.0, std::max(0.0, base_grid.buses[i].pd_mw));
        total_shed += clamped_shed;
        if (base_grid.buses[i].pd_mw > 1e-9) {
            const double keep_ratio = std::max(0.0, (base_grid.buses[i].pd_mw - clamped_shed) / base_grid.buses[i].pd_mw);
            post_grid.buses[i].pd_mw = base_grid.buses[i].pd_mw * keep_ratio;
            post_grid.buses[i].qd_mvar = base_grid.buses[i].qd_mvar * keep_ratio;
        }
    }
    rep.total_load_shed_mw = total_shed;
    rep.load_shed_pct = (base_total_load > 1e-9) ? (100.0 * total_shed / base_total_load) : 0.0;
    rep.accounting_ok = acct_ok;

    // Apply emergency redispatch if supplied
    if (!state.redispatch_pg_mw.empty()) {
        for (int g = 0; g < ng; ++g) {
            if (!std::isfinite(state.redispatch_pg_mw[g])) {
                rep.accounting_ok = false;
                return rep;
            }
            if (post_grid.gens[g].in_service) {
                post_grid.gens[g].pg_mw = state.redispatch_pg_mw[g];
            }
        }
    }

    if (!state.survived) {
        rep.all_ok = false;
        return rep;
    }

    // Verify surviving steady-state with frozen v1 oracle::verify
    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = opts.mismatch_tol_pu;
    pf_opts.thermal_tol_mva = opts.thermal_tol_mva;
    pf_opts.gen_tol_mw = opts.gen_tol_mw;
    pf_opts.enforce_voltage_bounds = opts.enforce_voltage_bounds;
    pf_opts.enforce_gen_bounds = opts.enforce_gen_bounds;
    pf_opts.enforce_thermal_limits = opts.enforce_thermal_limits;

    rep.pf_report = oracle::verify(post_grid, state.final_sol, pf_opts);
    rep.kirchhoff_ok = rep.pf_report.valid_finite && rep.pf_report.kirchhoff_ok;
    rep.thermal_ok = rep.pf_report.thermal_ok;
    rep.voltage_ok = rep.pf_report.voltage_ok;
    rep.gen_bounds_ok = rep.pf_report.gen_bounds_ok;
    rep.max_mismatch_pu = rep.pf_report.max_mismatch_pu;
    rep.max_line_loading_pct = rep.pf_report.max_line_loading_pct;
    rep.thermal_violations = rep.pf_report.thermal_violations;

    rep.all_ok = rep.valid_inputs && rep.accounting_ok &&
                 rep.kirchhoff_ok &&
                 (!opts.enforce_thermal_limits || rep.thermal_ok) &&
                 (!opts.enforce_gen_bounds || rep.gen_bounds_ok) &&
                 (!opts.enforce_voltage_bounds || rep.voltage_ok);
    return rep;
}

} // namespace oracle_v3
} // namespace northstar
