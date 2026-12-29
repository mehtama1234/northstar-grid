// ============================================================================
// NorthStar-Grid v3.0.0 — Adversarial Unit Tests for Frozen v3 Oracle
// Tests 16 adversarial & positive cases for:
//   - 24-Hour Security-Constrained Unit Commitment (SCUC) Verifier
//   - N-1-1 Cascading Contingency Verifier
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v3_oracle.hpp"
#include "../solvers/v1_sparse_nr.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace northstar;
using namespace northstar::solvers;

static int g_passed = 0;
static int g_failed = 0;

static void check(bool cond, const char* name) {
    if (cond) {
        std::cout << "  [PASS] " << name << "\n";
        g_passed++;
    } else {
        std::cerr << "  [FAIL] " << name << "\n";
        g_failed++;
    }
}

// Build a clean 24-hour IEEE-14 SCUC problem + golden valid schedule
static void make_valid_scuc_case(SCUCProblem& prob, SCUCSchedule& sched) {
    prob = SCUCProblem{};
    prob.name = "IEEE-14-SCUC-Test";
    prob.base_grid = data::make_ieee14();
    prob.horizon_hours = 24;
    prob.renewable_reserve_frac = 0.10;

    // 5 generators in IEEE-14
    const int ng = static_cast<int>(prob.base_grid.gens.size());
    prob.units.resize(ng);
    for (int g = 0; g < ng; ++g) {
        SCUCUnitSpec us;
        us.gen_idx = g;
        us.min_up_hr = 3;
        us.min_down_hr = 3;
        us.ramp_up_mw_hr = 60.0;
        us.ramp_down_mw_hr = 60.0;
        us.startup_cost_usd = 200.0;
        us.shutdown_cost_usd = 40.0;
        us.init_status = 1;
        us.init_hours_in_state = 4;
        us.init_pg_mw = prob.base_grid.gens[g].pg_mw;
        prob.units[g] = us;
    }
    // Give slack gen generous ramp & init_pg close to actual solved slack
    prob.units[0].ramp_up_mw_hr = 120.0;
    prob.units[0].ramp_down_mw_hr = 120.0;

    prob.bess.bus = 3; // PQ bus 3
    prob.bess.p_max_mw = 40.0;
    prob.bess.e_max_mwh = 160.0;
    prob.bess.soc_min_mwh = 20.0;
    prob.bess.soc_max_mwh = 150.0;
    prob.bess.soc_init_mwh = 80.0;
    prob.bess.soc_final_min_mwh = 80.0;
    prob.bess.eta_charge = 0.92;
    prob.bess.eta_discharge = 0.92;

    prob.hourly_grids.resize(24);
    prob.hourly_renewable_mw.resize(24);
    sched.hours.resize(24);

    double soc = prob.bess.soc_init_mwh;
    NRConfig cfg;
    cfg.tol_pu = 1e-11;

    for (int t = 0; t < 24; ++t) {
        Grid gt = prob.base_grid;
        const double scale = 0.90 + 0.12 * std::sin(2.0 * 3.141592653589793 * (t - 6) / 24.0);
        for (auto& b : gt.buses) {
            b.pd_mw *= scale;
            b.qd_mvar *= scale;
        }
        prob.hourly_grids[t] = gt;
        prob.hourly_renewable_mw[t] = 20.0;

        SCUCHourState h;
        h.u.assign(ng, 1);
        // Turn off gen 4 (bus 7, P=10 MW) during hours 0..5 (6 hrs >= min_down 3), then on 6..23 (18 hrs >= min_up 3)
        if (t < 6) {
            h.u[4] = 0;
        }
        h.pg_mw.resize(ng, 0.0);
        for (int g = 0; g < ng; ++g) {
            h.pg_mw[g] = h.u[g] ? prob.base_grid.gens[g].pg_mw : 0.0;
        }
        // Gentle symmetric BESS cycle: charge 10 MW in hours 1..4, discharge 8.464 MW in hours 16..19
        // Net delta SoC = 4 * (0.92 * 10) - 4 * (8.464 / 0.92) = 36.8 - 36.8 = 0.0 MWh
        if (t >= 1 && t <= 4) {
            h.bess_charge_mw = 10.0;
            h.bess_discharge_mw = 0.0;
        } else if (t >= 16 && t <= 19) {
            h.bess_charge_mw = 0.0;
            h.bess_discharge_mw = 8.464;
        }
        soc = soc + prob.bess.eta_charge * h.bess_charge_mw
                  - (h.bess_discharge_mw / prob.bess.eta_discharge);
        h.bess_soc_after_mwh = soc;
        h.bess_reserve_mw = 15.0;

        Grid g_eval = oracle_v3::build_scuc_hour_grid(prob, t, h);
        h.pf_sol = solve_v1_sparse_nr(g_eval, cfg);
        auto pf_rep = oracle::verify(g_eval, h.pf_sol);
        h.pg_mw[0] = pf_rep.resolved_Pg_mw[0];
        if (t == 0) {
            prob.units[0].init_pg_mw = h.pg_mw[0];
        }
        sched.hours[t] = h;
    }
}

int main() {
    std::cout << "=== NorthStar-Grid v3.0.0 Adversarial v3 Oracle Tests ===\n";

    SCUCProblem prob;
    SCUCSchedule golden_sched;
    make_valid_scuc_case(prob, golden_sched);

    // Test 1: Valid 24h SCUC schedule accepted
    {
        auto rep = oracle_v3::verify_scuc(prob, golden_sched);
        check(rep.all_ok && rep.hours_verified == 24 && rep.worst_mismatch_pu < 1e-8,
              "T01: Valid 24h SCUC schedule accepted (24/24 hours, < 1e-8 p.u.)");
    }

    // Test 2: Min up-time violation rejected
    {
        SCUCSchedule s = golden_sched;
        // Gen 4 turns on at t=6; turning it off at t=7 violates min_up_hr = 3
        s.hours[7].u[4] = 0;
        s.hours[7].pg_mw[4] = 0.0;
        Grid g7 = oracle_v3::build_scuc_hour_grid(prob, 7, s.hours[7]);
        s.hours[7].pf_sol = solve_v1_sparse_nr(g7);
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.min_up_down_ok && rep.min_up_violations > 0,
              "T02: Min up-time violation rejected");
    }

    // Test 3: Min down-time violation rejected
    {
        SCUCSchedule s = golden_sched;
        // Gen 4 turns off at t=0; turning it back on at t=1 violates min_down_hr = 3
        s.hours[1].u[4] = 1;
        s.hours[1].pg_mw[4] = 10.0;
        Grid g1 = oracle_v3::build_scuc_hour_grid(prob, 1, s.hours[1]);
        s.hours[1].pf_sol = solve_v1_sparse_nr(g1);
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.min_up_down_ok && rep.min_down_violations > 0,
              "T03: Min down-time violation rejected");
    }

    // Test 4: Ramp-up violation rejected
    {
        SCUCSchedule s = golden_sched;
        // Gen 1 has ramp_up = 60 MW/hr; jump from 45 MW at t=9 to 125 MW at t=10 (+80 MW)
        s.hours[10].pg_mw[1] = 125.0;
        Grid g10 = oracle_v3::build_scuc_hour_grid(prob, 10, s.hours[10]);
        s.hours[10].pf_sol = solve_v1_sparse_nr(g10);
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.ramp_ok && rep.ramp_violations > 0,
              "T04: Ramp-up rate limit violation rejected");
    }

    // Test 5: Ramp-down violation rejected
    {
        SCUCSchedule s = golden_sched;
        SCUCProblem p2 = prob;
        p2.units[1].ramp_down_mw_hr = 20.0;
        // Drop Gen 1 from 45 MW at t=9 to 15 MW at t=10 (-30 MW > 20 MW/hr)
        s.hours[10].pg_mw[1] = 15.0;
        Grid g10 = oracle_v3::build_scuc_hour_grid(p2, 10, s.hours[10]);
        s.hours[10].pf_sol = solve_v1_sparse_nr(g10);
        auto rep = oracle_v3::verify_scuc(p2, s);
        check(!rep.all_ok && !rep.ramp_ok && rep.ramp_violations > 0,
              "T05: Ramp-down rate limit violation rejected");
    }

    // Test 6: Generator P_max bound violation rejected
    {
        SCUCSchedule s = golden_sched;
        // Gen 2 has P_max = 100 MW; set to 115 MW
        s.hours[12].pg_mw[2] = 115.0;
        Grid g12 = oracle_v3::build_scuc_hour_grid(prob, 12, s.hours[12]);
        s.hours[12].pf_sol = solve_v1_sparse_nr(g12);
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.gen_bounds_ok && rep.gen_bound_violations > 0,
              "T06: Generator P_max bound violation rejected");
    }

    // Test 7: Offline generator with non-zero dispatch (u_i == 0, P_i > 0) rejected
    {
        SCUCSchedule s = golden_sched;
        s.hours[2].u[4] = 0;
        s.hours[2].pg_mw[4] = 12.0; // non-zero while offline
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.gen_bounds_ok && rep.gen_bound_violations > 0,
              "T07: Offline generator non-zero dispatch rejected");
    }

    // Test 8: Spinning reserve shortfall rejected
    {
        SCUCProblem p2 = prob;
        // Inflate renewable forecast at hour 14 so 10% renewable + max_online exceeds available headroom
        p2.hourly_renewable_mw[14] = 6000.0;
        auto rep = oracle_v3::verify_scuc(p2, golden_sched);
        check(!rep.all_ok && !rep.reserve_ok && rep.reserve_violations > 0,
              "T08: Spinning reserve shortfall rejected");
    }

    // Test 9: BESS SoC overflow rejected
    {
        SCUCSchedule s = golden_sched;
        // Charge 40 MW across hours 1..4 => +147.2 MWh => SoC 227.2 > 150 MWh
        double soc = prob.bess.soc_init_mwh;
        for (int t = 0; t < 24; ++t) {
            if (t >= 1 && t <= 4) s.hours[t].bess_charge_mw = 40.0;
            soc = soc + prob.bess.eta_charge * s.hours[t].bess_charge_mw
                      - (s.hours[t].bess_discharge_mw / prob.bess.eta_discharge);
            s.hours[t].bess_soc_after_mwh = soc;
        }
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.bess_ok && rep.bess_violations > 0,
              "T09: BESS SoC overflow (> soc_max) rejected");
    }

    // Test 10: BESS energy conservation violation (forged SoC) rejected
    {
        SCUCSchedule s = golden_sched;
        s.hours[5].bess_soc_after_mwh += 5.0; // violates round-trip conservation
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.bess_ok && rep.bess_violations > 0,
              "T10: BESS round-trip energy conservation forgery rejected");
    }

    // Test 11: BESS simultaneous charge & discharge rejected
    {
        SCUCSchedule s = golden_sched;
        s.hours[8].bess_charge_mw = 5.0;
        s.hours[8].bess_discharge_mw = 5.0;
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.bess_ok && rep.bess_violations > 0,
              "T11: BESS simultaneous charge and discharge rejected");
    }

    // Test 12: AC power flow Kirchhoff violation at one hour rejected
    {
        SCUCSchedule s = golden_sched;
        s.hours[11].pf_sol.theta[3] += 0.05; // perturb angle => large Kirchhoff mismatch
        auto rep = oracle_v3::verify_scuc(prob, s);
        check(!rep.all_ok && !rep.ac_pf_ok && rep.pf_violations == 1 && rep.hours_verified == 23,
              "T12: AC power flow Kirchhoff violation (> 1e-8 p.u.) rejected");
    }

    // --- N-1-1 Cascading Contingency Verifier Tests ---
    const Grid g30 = data::make_ieee30();

    // Test 13: Valid N-1-1 surviving post-cascade state accepted
    {
        CascadeOutageState st;
        st.initial_branch_1 = 2;  // non-bridge
        st.initial_branch_2 = 5;  // non-bridge
        st.tripped_branches = {19};
        st.load_shed_mw.assign(g30.buses.size(), 0.0);
        st.load_shed_mw[4] = 10.0; // shed 10 MW at bus 4
        st.survived = true;

        Grid post = g30;
        post.branches[2].in_service = false;
        post.branches[5].in_service = false;
        post.branches[19].in_service = false;
        const double keep = (post.buses[4].pd_mw - 10.0) / post.buses[4].pd_mw;
        post.buses[4].pd_mw *= keep;
        post.buses[4].qd_mvar *= keep;
        st.final_sol = solve_v1_sparse_nr(post);

        auto rep = oracle_v3::verify_n11_cascade(g30, st);
        check(rep.all_ok && rep.kirchhoff_ok && rep.thermal_ok && rep.accounting_ok &&
              rep.total_outaged_branches == 3 && std::abs(rep.total_load_shed_mw - 10.0) < 1e-6,
              "T13: Valid N-1-1 post-cascade surviving state accepted");
    }

    // Test 14: N-1-1 post-cascade thermal overload (S_ij > S_max) rejected
    {
        Grid tight = g30;
        for (auto& br : tight.branches) br.rate_a_mva *= 0.25; // force thermal overload

        CascadeOutageState st;
        st.initial_branch_1 = 2;
        st.initial_branch_2 = 5;
        st.survived = true;

        Grid post = tight;
        post.branches[2].in_service = false;
        post.branches[5].in_service = false;
        st.final_sol = solve_v1_sparse_nr(post);

        auto rep = oracle_v3::verify_n11_cascade(tight, st);
        check(!rep.all_ok && rep.kirchhoff_ok && !rep.thermal_ok && rep.thermal_violations > 0,
              "T14: N-1-1 post-cascade thermal overload (S_ij > S_max) rejected");
    }

    // Test 15: N-1-1 post-cascade Kirchhoff mismatch (> 1e-8) rejected
    {
        CascadeOutageState st;
        st.initial_branch_1 = 2;
        st.initial_branch_2 = 5;
        st.survived = true;

        Grid post = g30;
        post.branches[2].in_service = false;
        post.branches[5].in_service = false;
        st.final_sol = solve_v1_sparse_nr(post);
        st.final_sol.V[6] += 0.02; // corrupt voltage => Kirchhoff mismatch > 1e-8

        auto rep = oracle_v3::verify_n11_cascade(g30, st);
        check(!rep.all_ok && !rep.kirchhoff_ok && rep.max_mismatch_pu > 1e-8,
              "T15: N-1-1 post-cascade Kirchhoff mismatch (> 1e-8) rejected");
    }

    // Test 16: N-1-1 invalid load shedding / duplicate branch accounting rejected
    {
        CascadeOutageState st;
        st.initial_branch_1 = 2;
        st.initial_branch_2 = 5;
        st.tripped_branches = {2}; // duplicate of initial_branch_1
        st.load_shed_mw.assign(g30.buses.size(), 0.0);
        st.load_shed_mw[4] = 999.0; // exceeds bus load
        st.survived = true;

        Grid post = g30;
        post.branches[2].in_service = false;
        post.branches[5].in_service = false;
        st.final_sol = solve_v1_sparse_nr(post);

        auto rep = oracle_v3::verify_n11_cascade(g30, st);
        check(!rep.all_ok && !rep.accounting_ok,
              "T16: N-1-1 invalid load-shed & duplicate branch accounting rejected");
    }

    std::cout << "=== v3 Oracle Tests Summary: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
