// ============================================================================
// NorthStar-Grid v2.0.0 — Adversarial Physics & Numerical Unit Test Suite
//   1. RK4 O(dt^4) convergence order verification (Richardson ratio ~ 16)
//   2. Pre-fault swing equilibrium (< 1e-12 p.u.) & CCT separatrix (IEEE-14/30)
//   3. RCM sparse ordering equivalence (< 1e-11) & bandwidth reduction (14..1000)
//   4. SC-AC-OPF N-1 feasibility (0 thermal & 0 voltage violations verified by
//      frozen external oracle on base + every non-bridge N-1 contingency)
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../solvers/v1_sparse_nr.hpp"
#include "../solvers/v2_rcm_sparse_pf.hpp"
#include "../solvers/v3_sc_ac_opf.hpp"
#include "../solvers/v4_transient_stability.hpp"

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using namespace northstar;
using namespace northstar::solvers;

static int g_failures = 0;

static void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        g_failures++;
    } else {
        std::cout << "[PASS] " << msg << "\n";
    }
}

// Test 1: RK4 O(dt^4) convergence order via step halving (dt, dt/2, dt/4)
static void test_rk4_fourth_order_convergence() {
    Grid g = data::make_ieee14();
    PowerFlowSolution pf = solve_v1_sparse_nr(g);
    OracleReport rep = oracle::verify(g, pf);
    check(rep.all_ok, "RK4 test: IEEE-14 pre-fault AC PF passes frozen oracle");

    TransientCaseConfig cfg;
    cfg.fault_bus = 0;
    cfg.cleared_branch = 0; // line 0-1
    TransientModel model = build_transient_model(g, pf, rep, cfg);
    check(model.valid && model.prefault_mismatch_pu < 1e-12,
          "RK4 test: Kron-reduced pre-fault equilibrium < 1e-12 p.u. (got " +
          std::to_string(model.prefault_mismatch_pu) + ")");

    // Integrate smooth post-fault segment after 0.08 s fault with dt = 0.005, 0.0025, 0.00125
    // Exact clearing time 0.08 s is an exact integer multiple (16, 32, 64) of all three step sizes!
    const double t_clear = 0.08;
    const double t_end = 0.40;
    auto s1 = simulate_transient_rk4(model, t_clear, 0.00500, t_end, 180.0, false);
    auto s2 = simulate_transient_rk4(model, t_clear, 0.00250, t_end, 180.0, false);
    auto s4 = simulate_transient_rk4(model, t_clear, 0.00125, t_end, 180.0, false);

    double err_12 = 0.0, err_24 = 0.0;
    for (size_t i = 0; i < s1.final_delta_rad.size(); ++i) {
        double d12 = s1.final_delta_rad[i] - s2.final_delta_rad[i];
        double w12 = s1.final_omega_rad_s[i] - s2.final_omega_rad_s[i];
        double d24 = s2.final_delta_rad[i] - s4.final_delta_rad[i];
        double w24 = s2.final_omega_rad_s[i] - s4.final_omega_rad_s[i];
        err_12 += d12 * d12 + w12 * w12;
        err_24 += d24 * d24 + w24 * w24;
    }
    err_12 = std::sqrt(err_12);
    err_24 = std::sqrt(err_24);

    const double ratio = err_12 / std::max(err_24, 1e-30);
    const double order = std::log2(ratio);
    std::cout << std::fixed << std::setprecision(4)
              << "       RK4 step-halving: err(dt=0.005->0.0025)=" << std::scientific << err_12
              << ", err(dt=0.0025->0.00125)=" << err_24
              << ", ratio=" << std::fixed << ratio << " (order=" << order << ")\n";
    check(order > 3.90 && order < 4.10,
          "RK4 convergence order is O(dt^4) (measured p=" + std::to_string(order) + ")");
}

// Test 2: Transient stability CCT & separatrix on IEEE-14 and IEEE-30
static void test_transient_stability_cct() {
    {
        Grid g14 = data::make_ieee14();
        TransientCaseConfig cfg;
        cfg.fault_bus = 0;
        cfg.cleared_branch = 0;
        cfg.dt_sec = 0.002;
        cfg.t_end_sec = 2.0;
        auto st = run_transient_stability_study(g14, cfg);
        std::cout << std::fixed << std::setprecision(4)
                  << "       IEEE-14 3ph fault@bus0 (trip br0): CCT=" << st.cct_sec
                  << "s | stable_spread=" << std::setprecision(2) << st.stable_sim.max_angle_spread_deg
                  << " deg | unstable_spread=" << st.unstable_sim.max_angle_spread_deg
                  << " deg | eq_mis=" << std::scientific << st.prefault_power_mismatch_pu << "\n";
        check(st.prefault_equilibrium_ok, "IEEE-14 transient pre-fault equilibrium < 1e-12 p.u.");
        check(st.cct_sec > 0.05 && st.cct_sec < 1.0, "IEEE-14 CCT physically bounded (0.05s < CCT < 1.0s)");
        check(st.separatrix_verified, "IEEE-14 stable (<CCT) vs unstable (>CCT) separatrix verified (< 180 deg)");
    }
    {
        Grid g30 = data::make_ieee30();
        TransientCaseConfig cfg;
        cfg.fault_bus = 0;
        cfg.cleared_branch = 0;
        cfg.dt_sec = 0.002;
        cfg.t_end_sec = 2.0;
        auto st = run_transient_stability_study(g30, cfg);
        std::cout << std::fixed << std::setprecision(4)
                  << "       IEEE-30 3ph fault@bus0 (trip br0): CCT=" << st.cct_sec
                  << "s | stable_spread=" << std::setprecision(2) << st.stable_sim.max_angle_spread_deg
                  << " deg | unstable_spread=" << st.unstable_sim.max_angle_spread_deg
                  << " deg | eq_mis=" << std::scientific << st.prefault_power_mismatch_pu << "\n";
        check(st.prefault_equilibrium_ok, "IEEE-30 transient pre-fault equilibrium < 1e-12 p.u.");
        check(st.cct_sec > 0.05 && st.cct_sec < 1.0, "IEEE-30 CCT physically bounded (0.05s < CCT < 1.0s)");
        check(st.separatrix_verified, "IEEE-30 stable (<CCT) vs unstable (>CCT) separatrix verified (< 180 deg)");
    }
}

// Test 3: RCM Sparse PF equivalence & bandwidth reduction across all 6 grids
static void test_rcm_sparse_equivalence() {
    std::vector<Grid> grids = {
        data::make_ieee14(),
        data::make_ieee30(),
        data::make_ieee57(),
        data::make_ieee118(),
        data::make_ieee300(),
        data::make_grid1000()
    };

    for (const auto& g : grids) {
        auto s1 = solve_v1_sparse_nr(g);
        RCMStats st;
        auto s2 = solve_v2_rcm_sparse_pf(g, NRConfig{}, nullptr, &st, 4);
        auto rep2 = oracle::verify(g, s2);

        double max_dv = 0.0, max_dt = 0.0;
        for (size_t i = 0; i < g.buses.size(); ++i) {
            max_dv = std::max(max_dv, std::abs(s1.V[i] - s2.V[i]));
            max_dt = std::max(max_dt, std::abs(s1.theta[i] - s2.theta[i]));
        }

        check(s2.converged && rep2.all_ok && rep2.max_mismatch_pu < 1e-11,
              g.name + " v2_rcm_sparse_pf passes frozen oracle (< 1e-11 p.u.)");
        check(max_dv < 1e-11 && max_dt < 1e-11,
              g.name + " v2_rcm_sparse_pf matches v1_sparse_nr (< 1e-11)");
        if (g.buses.size() >= 300) {
            check(st.bandwidth_after * 10 < st.bandwidth_before,
                  g.name + " RCM reduces matrix bandwidth >10x (" +
                  std::to_string(st.bandwidth_before) + " -> " +
                  std::to_string(st.bandwidth_after) + ")");
        }
    }
}

// Test 4: SC-AC-OPF N-1 Feasibility verified independently by frozen oracle
static void test_sc_ac_opf_feasibility() {
    for (const auto& g : {data::make_ieee14_sc(), data::make_ieee30_sc()}) {
        auto res = solve_sc_ac_opf(g, 4, 6);
        check(res.base_n1_critical_before > 0,
              g.name + " base N-0 AC-OPF has real N-1 violations (" +
              std::to_string(res.base_n1_critical_before) + " critical)");
        check(res.base_oracle_ok,
              g.name + " SC-AC-OPF base case passes frozen oracle");
        check(res.all_n1_secure && res.sc_n1_critical_after == 0 &&
              res.post_contingency_thermal_violations == 0 &&
              res.post_contingency_voltage_violations == 0,
              g.name + " SC-AC-OPF achieves 0 post-contingency thermal & 0 voltage violations");

        // Independent frozen-oracle audit of EVERY non-bridge N-1 contingency
        auto is_bridge = find_bridge_branches(res.optimized_grid);
        int audited = 0;
        int audit_ok = 0;
        NRConfig nr_cfg;
        nr_cfg.warm_start = true;
        nr_cfg.tol_pu = 1e-11;
        for (size_t l = 0; l < res.optimized_grid.branches.size(); ++l) {
            if (!res.optimized_grid.branches[l].in_service || is_bridge[l]) continue;
            audited++;
            Grid gc = res.optimized_grid;
            gc.branches[l].in_service = false;
            auto sc = solve_v1_sparse_nr(gc, nr_cfg, &res.base_solution);
            OracleOptions opts;
            opts.enforce_voltage_bounds = true;
            opts.enforce_gen_bounds = false;
            opts.enforce_thermal_limits = true;
            auto rep = oracle::verify(gc, sc, opts);
            if (rep.all_ok) audit_ok++;
        }
        check(audit_ok == audited,
              g.name + " independent frozen-oracle N-1 audit (" +
              std::to_string(audit_ok) + "/" + std::to_string(audited) + " secure)");
    }
}

int main() {
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v2.0.0 — Adversarial Physics Unit Tests\n";
    std::cout << "====================================================================\n";

    test_rk4_fourth_order_convergence();
    test_transient_stability_cct();
    test_rcm_sparse_equivalence();
    test_sc_ac_opf_feasibility();

    if (g_failures > 0) {
        std::cerr << "\n[FAIL] " << g_failures << " v2 physics tests FAILED!\n";
        return 1;
    }
    std::cout << "\nALL NORTHSTAR-GRID v2.0.0 ADVERSARIAL PHYSICS TESTS PASSED.\n";
    return 0;
}
