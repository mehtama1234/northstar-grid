// ============================================================================
// NorthStar-Grid v6.0.0 — Adversarial Unit Tests for Frozen v6 Oracle
// Tests 16 adversarial & positive cases for:
//   - Hybrid AC / Multi-Terminal VSC-HVDC Power Flow Oracle (v11):
//     exact AC Kirchhoff (< 1e-10), DC nodal Kirchhoff (< 1e-11), VSC
//     converter loss model & active-power conservation (< 1e-11), converter
//     MVA ratings, DC & AC voltage bounds [0.95, 1.05] p.u.
//   - Three-Phase Unbalanced Distribution Feeder Oracle (v12):
//     exact 3x3 mutually-coupled complex Kirchhoff (< 1e-10), voltage bounds
//     [0.95, 1.05] p.u., exact Fortescue symmetrical-components IEC VUF,
//     37-node & 123-node phase-rebalancing optimization.
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v6_oracle.hpp"
#include "../solvers/v11_hvdc_ac_hybrid.hpp"
#include "../solvers/v12_three_phase_dist.hpp"

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>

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

int main() {
    std::cout << "=== NorthStar-Grid v6.0.0 Adversarial v6 Oracle Tests ===\n";

    // ------------------------------------------------------------------------
    // Part A: Hybrid AC / 4-Terminal VSC-HVDC Oracle & v11 Solver (T01..T08)
    // ------------------------------------------------------------------------
    const HVDCHybridSystem hvdc_sys = make_ieee30_hvdc_4term();
    const HVDCHybridSolution hvdc_sol = solve_v11_hvdc_ac_hybrid(hvdc_sys);

    // T01: Valid v11 Hybrid AC / 4-Terminal VSC-HVDC solution accepted
    {
        auto rep = oracle_v6::verify_hvdc_hybrid(hvdc_sys, hvdc_sol);
        std::cout << std::scientific << std::setprecision(2)
                  << "    [info] v11 HVDC: ac_mis=" << rep.max_ac_mismatch_pu
                  << ", dc_mis=" << rep.max_dc_mismatch_pu
                  << ", conv_bal=" << rep.max_conv_balance_err_pu
                  << std::fixed << std::setprecision(4)
                  << ", V_dc=[" << rep.min_v_dc_pu << ", " << rep.max_v_dc_pu << "]"
                  << ", V_ac=[" << rep.min_v_ac_pu << ", " << rep.max_v_ac_pu << "]"
                  << ", max_conv_load=" << std::setprecision(1) << rep.max_conv_loading_pct << "%\n";
        check(hvdc_sol.converged && rep.all_ok &&
              rep.max_ac_mismatch_pu < 1e-12 &&
              rep.max_dc_mismatch_pu < 1e-12 &&
              rep.max_conv_balance_err_pu < 1e-12 &&
              rep.min_v_dc_pu >= 0.95 && rep.max_v_dc_pu <= 1.05,
              "T01: Valid v11 IEEE-30 + 4-Terminal +/-500kV VSC-HVDC accepted (< 1e-12 p.u.)");
    }

    // T02: Broken AC Kirchhoff mismatch (> 1e-10 p.u.) rejected
    {
        HVDCHybridSolution bad = hvdc_sol;
        bad.ac_sol.V[15] += 1e-5; // Perturb PQ AC bus voltage
        auto rep = oracle_v6::verify_hvdc_hybrid(hvdc_sys, bad);
        check(!rep.all_ok && !rep.ac_kirchhoff_ok && rep.max_ac_mismatch_pu >= 1e-10,
              "T02: Broken AC Kirchhoff mismatch (> 1e-10 p.u.) rejected");
    }

    // T03: Broken DC-grid Kirchhoff mismatch (> 1e-11 p.u.) rejected
    {
        HVDCHybridSolution bad = hvdc_sol;
        bad.V_dc[1] += 1e-5; // Perturb non-slack DC bus voltage -> breaks V_dc * (G_dc * V_dc)
        auto rep = oracle_v6::verify_hvdc_hybrid(hvdc_sys, bad);
        check(!rep.all_ok && !rep.dc_kirchhoff_ok && rep.max_dc_mismatch_pu >= 1e-11,
              "T03: Broken DC nodal Kirchhoff mismatch (> 1e-11 p.u.) rejected");
    }

    // T04: Broken VSC converter active-power conservation rejected
    {
        HVDCHybridSolution bad = hvdc_sol;
        bad.P_dc_conv_pu[0] += 1e-4; // Breaks |P_ac_conv + P_dc_conv + P_loss_conv|
        auto rep = oracle_v6::verify_hvdc_hybrid(hvdc_sys, bad);
        check(!rep.all_ok && !rep.converter_balance_ok && rep.max_conv_balance_err_pu >= 1e-11,
              "T04: Broken VSC converter active-power conservation rejected");
    }

    // T05: Fake lossless converter (tampered P_loss_conv even if sum == 0) rejected
    {
        HVDCHybridSolution bad = hvdc_sol;
        const double fake_drop = 0.002;
        bad.P_loss_conv_pu[1] -= fake_drop;
        bad.P_dc_conv_pu[1] += fake_drop; // Keeps P_ac + P_dc + P_loss == 0, violates loss model
        auto rep = oracle_v6::verify_hvdc_hybrid(hvdc_sys, bad);
        check(!rep.all_ok && !rep.converter_balance_ok && rep.max_conv_loss_model_err_pu >= 1e-11,
              "T05: Tampered VSC converter loss model rejected");
    }

    // T06: Converter MVA rating overload rejected
    {
        HVDCHybridSystem tight = hvdc_sys;
        tight.converters[0].s_max_mva = 120.0; // VSC-0 carries ~150.7 MVA > 120 MVA
        auto rep = oracle_v6::verify_hvdc_hybrid(tight, hvdc_sol);
        check(!rep.all_ok && !rep.converter_mva_ok && rep.conv_mva_violations >= 1,
              "T06: VSC converter MVA overload (sqrt(P^2+Q^2) > S_max) rejected");
    }

    // T07: DC bus overvoltage (> 1.05 p.u.) rejected
    {
        HVDCHybridSystem ov_sys = hvdc_sys;
        ov_sys.dc_buses[3].v_dc_set_pu = 1.055;
        HVDCHybridSolution ov_sol = solve_v11_hvdc_ac_hybrid(ov_sys);
        auto rep = oracle_v6::verify_hvdc_hybrid(ov_sys, ov_sol);
        check(ov_sol.converged && rep.dc_kirchhoff_ok && !rep.dc_voltage_ok && !rep.all_ok,
              "T07: DC bus overvoltage (> 1.05 p.u.) rejected");
    }

    // T08: DC bus undervoltage (< 0.95 p.u.) and NaN voltage rejected
    {
        HVDCHybridSystem uv_sys = hvdc_sys;
        uv_sys.dc_buses[3].v_dc_set_pu = 0.942;
        HVDCHybridSolution uv_sol = solve_v11_hvdc_ac_hybrid(uv_sys);
        auto rep_uv = oracle_v6::verify_hvdc_hybrid(uv_sys, uv_sol);

        HVDCHybridSolution nan_sol = hvdc_sol;
        nan_sol.V_dc[2] = std::numeric_limits<double>::quiet_NaN();
        auto rep_nan = oracle_v6::verify_hvdc_hybrid(hvdc_sys, nan_sol);

        check(!rep_uv.dc_voltage_ok && !rep_uv.all_ok && !rep_nan.valid_inputs && !rep_nan.all_ok,
              "T08: DC bus undervoltage (< 0.95 p.u.) and NaN state rejected");
    }

    // ------------------------------------------------------------------------
    // Part B: Three-Phase Unbalanced Distribution Oracle & v12 Solver (T09..T16)
    // ------------------------------------------------------------------------
    const ThreePhaseFeeder f37 = make_ieee37_unbalanced_feeder();
    const ThreePhaseRebalanceResult r37 = optimize_v12_phase_rebalancing(f37);

    const ThreePhaseFeeder f123 = make_ieee123_unbalanced_feeder();
    const ThreePhaseRebalanceResult r123 = optimize_v12_phase_rebalancing(f123);

    // T09: Valid v12 37-node unbalanced + phase-rebalanced feeder accepted
    {
        std::cout << std::fixed << std::setprecision(3)
                  << "    [info] v12 37-node: VUF " << r37.vuf_before_pct << "% -> "
                  << r37.vuf_after_pct << "% | Loss " << r37.loss_before_kw << " -> "
                  << r37.loss_after_kw << " kW (-" << std::setprecision(1) << r37.loss_reduction_pct
                  << "%) | Vmin " << std::setprecision(4) << r37.min_v_before_pu << " -> "
                  << r37.min_v_after_pu << " | mis=" << std::scientific << std::setprecision(2)
                  << r37.after_report.max_mismatch_pu << "\n";
        check(r37.before_report.all_ok && r37.after_report.all_ok &&
              r37.after_report.max_mismatch_pu < 1e-12 &&
              r37.vuf_before_pct > 2.5 && r37.vuf_after_pct < 1.0 &&
              r37.after_report.vuf_iec_ok && r37.loss_after_kw < r37.loss_before_kw,
              "T09: Valid v12 37-node 3-phase rebalance accepted (VUF >2.5% -> <1.0%, mis <1e-12)");
    }

    // T10: Valid v12 123-node unbalanced + phase-rebalanced feeder accepted
    {
        std::cout << std::fixed << std::setprecision(3)
                  << "    [info] v12 123-node: VUF " << r123.vuf_before_pct << "% -> "
                  << r123.vuf_after_pct << "% | Loss " << r123.loss_before_kw << " -> "
                  << r123.loss_after_kw << " kW (-" << std::setprecision(1) << r123.loss_reduction_pct
                  << "%) | Vmin " << std::setprecision(4) << r123.min_v_before_pu << " -> "
                  << r123.min_v_after_pu << " | mis=" << std::scientific << std::setprecision(2)
                  << r123.after_report.max_mismatch_pu << "\n";
        check(r123.before_report.all_ok && r123.after_report.all_ok &&
              r123.after_report.max_mismatch_pu < 1e-12 &&
              r123.vuf_before_pct > 2.5 && r123.vuf_after_pct < 1.0 &&
              r123.after_report.vuf_iec_ok && r123.loss_after_kw < r123.loss_before_kw,
              "T10: Valid v12 123-node 3-phase rebalance accepted (VUF >2.5% -> <1.0%, mis <1e-12)");
    }

    // T11: Broken 3-phase mutually-coupled Kirchhoff mismatch (> 1e-10 p.u.) rejected
    {
        ThreePhaseSolution bad = r37.after_sol;
        bad.V[10][0] += Complex(1e-4, -1e-4); // Perturb phase A voltage at node 10
        auto rep = oracle_v6::verify_three_phase_feeder(r37.after_feeder, bad);
        check(!rep.all_ok && !rep.kirchhoff_ok && rep.max_mismatch_pu >= 1e-10,
              "T11: Broken 3-phase mutually-coupled Kirchhoff mismatch (> 1e-10 p.u.) rejected");
    }

    // T12: Wrong Fortescue symmetrical-components VUF reported rejected
    {
        ThreePhaseSolution bad = r37.after_sol;
        bad.reported_max_vuf_pct += 0.25; // Falsify VUF report
        auto rep = oracle_v6::verify_three_phase_feeder(r37.after_feeder, bad);
        check(!rep.all_ok && rep.kirchhoff_ok && !rep.vuf_reported_ok,
              "T12: Wrong Fortescue IEC VUF report rejected");
    }

    // T13: IEC VUF <= 2.0% limit enforcement rejects unbalanced baseline
    {
        ThreePhaseOracleOptions strict_opts;
        strict_opts.enforce_iec_vuf_limit = true;
        auto rep = oracle_v6::verify_three_phase_feeder(r37.before_feeder, r37.before_sol, strict_opts);
        check(!rep.all_ok && rep.kirchhoff_ok && !rep.vuf_iec_ok && rep.max_vuf_pct_calc > 2.0,
              "T13: Strict IEC VUF <= 2.0% gate rejects unbalanced baseline feeder");
    }

    // T14: Phase voltage magnitude bound violation rejected
    {
        ThreePhaseFeeder tight = r37.after_feeder;
        tight.nodes[18].v_min_pu = 1.045; // Force undervoltage violation on node 18
        auto rep = oracle_v6::verify_three_phase_feeder(tight, r37.after_sol);
        check(!rep.all_ok && rep.kirchhoff_ok && !rep.voltage_ok && rep.voltage_violations >= 1,
              "T14: Three-phase voltage magnitude bound violation rejected");
    }

    // T15: Tampered substation slack voltage rejected
    {
        ThreePhaseSolution bad = r37.after_sol;
        bad.V[0][0] += Complex(0.01, 0.0);
        auto rep = oracle_v6::verify_three_phase_feeder(r37.after_feeder, bad);
        check(!rep.all_ok && !rep.slack_ok,
              "T15: Tampered substation balanced slack voltage rejected");
    }

    // T16: Tampered reported 3-phase feeder loss (kW) rejected
    {
        ThreePhaseSolution bad = r37.after_sol;
        bad.reported_total_loss_kw *= 0.5;
        auto rep = oracle_v6::verify_three_phase_feeder(r37.after_feeder, bad);
        check(!rep.all_ok && rep.kirchhoff_ok && !rep.loss_reported_ok,
              "T16: Tampered 3-phase total loss report rejected");
    }

    std::cout << "=== v6 Oracle Test Summary: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
