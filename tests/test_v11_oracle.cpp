// ============================================================================
// NorthStar-Grid v11.0.0 — Adversarial & Physics Oracle Test Suite (v21 & v22)
// 20 positive + adversarial tests compiled under ASan+UBSan with -Werror
// ============================================================================

#include "../oracle/grid_v11_oracle.hpp"
#include "../solvers/v21_voltage_collapse_cpf.hpp"
#include "../solvers/v22_multiarea_agc.hpp"

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <omp.h>
#include <string>

using namespace northstar;
using namespace northstar::solvers;

static int g_pass = 0;
static int g_fail = 0;

static void check(bool cond, const std::string& label) {
    if (cond) {
        g_pass++;
        std::cout << "  [PASS] " << label << "\n";
    } else {
        g_fail++;
        std::cerr << "  [FAIL] " << label << "\n";
    }
}

int main() {
    std::cout << "=== NorthStar-Grid v11.0.0 Adversarial & Physics Oracle Suite (20 Tests) ===\n";

    // ========================================================================
    // Part A: v21 Continuation Power Flow & Reactive VAR Margin Uplift
    // ========================================================================
    const auto p14 = make_ieee14_voltage_collapse_problem();
    const auto s14 = solve_v21_voltage_collapse_var(p14);
    const auto r14 = oracle_v11::verify_voltage_collapse_var(p14, s14);

    check(r14.all_ok &&
              r14.base_report.max_mismatch_pu < 1e-11 &&
              r14.comp_report.max_mismatch_pu < 1e-11 &&
              r14.base_report.jacobian_drop_ok &&
              r14.comp_report.jacobian_drop_ok &&
              r14.verified_margin_uplift_pct >= 15.0,
          "T01: v21 IEEE-14 CPF+VAR passes frozen v11 oracle (AC<1e-11, uplift>=15%)");

    const auto p30 = make_ieee30_voltage_collapse_problem();
    const auto s30 = solve_v21_voltage_collapse_var(p30);
    const auto r30 = oracle_v11::verify_voltage_collapse_var(p30, s30);

    check(r30.all_ok &&
              r30.base_report.max_mismatch_pu < 1e-11 &&
              r30.comp_report.max_mismatch_pu < 1e-11 &&
              r30.base_report.jacobian_drop_ok &&
              r30.comp_report.jacobian_drop_ok &&
              r30.verified_margin_uplift_pct >= 15.0,
          "T02: v21 IEEE-30 CPF+VAR passes frozen v11 oracle (AC<1e-11, uplift>=15%)");

    // T03: 64-scenario OpenMP CPF sweep exact parity & oracle pass
    {
        const int threads = omp_get_max_threads();
        const auto sw = benchmark_v21_cpf_sweep(64, threads);
        check(sw.scenarios_oracle_passed == 64 && sw.max_lambda_diff < 1e-12 && sw.speedup_x > 1.0,
              "T03: v21 64-Scenario OpenMP CPF sweep 64/64 PASS & deterministic");
    }

    // T04 [Adversarial]: Spoofed bus voltage at one traced point rejected (AC Kirchhoff)
    {
        auto bad = s14;
        bad.base_curve.points[bad.base_curve.points.size() / 2].V[13] += 1e-6;
        const auto rep = oracle_v11::verify_voltage_collapse_var(p14, bad);
        check(!rep.all_ok && !rep.base_report.kirchhoff_ok,
              "T04 [Adversarial]: Perturbed curve voltage rejected by AC Kirchhoff check");
    }

    // T05 [Adversarial]: Non-monotonic lambda sequence rejected
    {
        auto bad = s14;
        if (bad.base_curve.points.size() >= 4) {
            std::swap(bad.base_curve.points[1], bad.base_curve.points[2]);
        }
        const auto rep = oracle_v11::verify_voltage_collapse_var(p14, bad);
        check(!rep.all_ok && !rep.base_report.monotonic_ok,
              "T05 [Adversarial]: Non-monotonic lambda sequence rejected");
    }

    // T06 [Adversarial]: Prematurely truncated P-V curve (not at saddle-node nose) rejected
    {
        auto bad = s14;
        bad.base_curve.points.resize(std::min<size_t>(6, bad.base_curve.points.size() / 2));
        bad.base_curve.lambda_max = bad.base_curve.points.back().lambda;
        bad.base_curve.max_load_mw = bad.base_curve.lambda_max * bad.base_curve.base_load_mw;
        bad.base_curve.margin_mw = (bad.base_curve.lambda_max - 1.0) * bad.base_curve.base_load_mw;
        const auto rep = oracle_v11::verify_voltage_collapse_var(p14, bad);
        check(!rep.all_ok && (!rep.base_report.beyond_collapse_ok || !rep.base_report.jacobian_drop_ok),
              "T06 [Adversarial]: Truncated pre-nose curve rejected (beyond-collapse & Jacobian)");
    }

    // T07 [Adversarial]: Spoofed sigma_min_nose / det_ratio rejected
    {
        auto bad = s30;
        bad.base_curve.sigma_min_nose *= 0.25;
        const auto rep = oracle_v11::verify_voltage_collapse_var(p30, bad);
        check(!rep.all_ok && !rep.base_report.jacobian_drop_ok,
              "T07 [Adversarial]: Spoofed Jacobian sigma_min_nose rejected");
    }

    // T08 [Adversarial]: Illegal shunt VAR allocation on PV/Slack bus or over budget rejected
    {
        auto bad = s14;
        bad.var_allocations.push_back({0, 10.0}); // Bus 0 is SLACK
        bad.total_var_mvar += 10.0;
        const auto rep = oracle_v11::verify_voltage_collapse_var(p14, bad);
        check(!rep.all_ok && !rep.var_budget_ok,
              "T08 [Adversarial]: Shunt VAR allocated to Slack bus rejected");
    }

    // T09 [Adversarial]: Insufficient margin uplift (< 15%) rejected
    {
        auto p_strict = p14;
        p_strict.min_margin_uplift_pct = s14.margin_uplift_pct + 25.0;
        const auto rep = oracle_v11::verify_voltage_collapse_var(p_strict, s14);
        check(!rep.all_ok && !rep.uplift_ok,
              "T09 [Adversarial]: Insufficient voltage-collapse margin uplift rejected");
    }

    // T10 [Adversarial]: NaN voltage injected rejected
    {
        auto bad = s14;
        bad.comp_curve.points.back().V[8] = std::numeric_limits<double>::quiet_NaN();
        const auto rep = oracle_v11::verify_voltage_collapse_var(p14, bad);
        check(!rep.all_ok && !rep.comp_report.valid_finite,
              "T10 [Adversarial]: NaN bus voltage rejected");
    }

    // ========================================================================
    // Part B: v22 Multi-Area Interconnected Tie-Line AGC Restoration
    // ========================================================================
    const auto agc2 = solve_v22_agc_comparison(2, 100.0);
    const auto r_agc2 = oracle_v11::verify_multiarea_agc_comparison(
        agc2.sys_droop, agc2.traj_droop, agc2.sys_agc, agc2.traj_agc);

    check(r_agc2.all_ok &&
              r_agc2.droop_report.max_traj_err < 1e-9 &&
              r_agc2.agc_report.max_traj_err < 1e-9 &&
              r_agc2.agc_report.verified_min_nadir_hz > 59.5 &&
              r_agc2.agc_report.verified_max_abs_ss_freq_err_hz < 1e-3 &&
              r_agc2.agc_report.verified_max_abs_ss_ace_pu < 1e-3,
          "T11: v22 2-Area 100 MW AI-Campus AGC passes frozen v11 oracle (RK4<1e-9, BAL-001)");

    const auto agc3 = solve_v22_agc_comparison(3, 100.0);
    const auto r_agc3 = oracle_v11::verify_multiarea_agc_comparison(
        agc3.sys_droop, agc3.traj_droop, agc3.sys_agc, agc3.traj_agc);

    check(r_agc3.all_ok &&
              r_agc3.droop_report.max_traj_err < 1e-9 &&
              r_agc3.agc_report.max_traj_err < 1e-9 &&
              r_agc3.agc_report.verified_min_nadir_hz > 59.5 &&
              r_agc3.agc_report.verified_max_abs_ss_freq_err_hz < 1e-3 &&
              r_agc3.agc_report.verified_max_abs_ss_ace_pu < 1e-3,
          "T12: v22 3-Area 100 MW AI-Campus AGC passes frozen v11 oracle (RK4<1e-9, BAL-001)");

    // T13: 64-disturbance 3-Area AGC OpenMP sweep exact parity & oracle pass
    {
        const int threads = omp_get_max_threads();
        const auto sw = benchmark_v22_agc_sweep(64, threads);
        check(sw.disturbances_oracle_passed == 64 && sw.max_nadir_diff_hz < 1e-12 && sw.speedup_x > 1.0,
              "T13: v22 64-Disturbance OpenMP AGC sweep 64/64 PASS & deterministic");
    }

    // T14 [Adversarial]: Perturbed frequency trajectory (+1e-5 Hz) rejected by RK4 oracle
    {
        auto bad = agc3.traj_agc;
        bad.freq_hz[0][bad.freq_hz[0].size() / 2] += 1e-5;
        const auto rep = oracle_v11::verify_multiarea_agc_trajectory(agc3.sys_agc, bad);
        check(!rep.all_ok && !rep.trajectory_ok && rep.max_freq_err_hz >= 9e-6,
              "T14 [Adversarial]: Perturbed frequency trajectory rejected by RK4 oracle");
    }

    // T15 [Adversarial]: Spoofed ACE trajectory rejected
    {
        auto bad = agc3.traj_agc;
        bad.ace_pu[1][100] += 1e-4;
        const auto rep = oracle_v11::verify_multiarea_agc_trajectory(agc3.sys_agc, bad);
        check(!rep.all_ok && !rep.trajectory_ok && rep.max_ace_err_pu >= 9e-5,
              "T15 [Adversarial]: Spoofed ACE trajectory rejected");
    }

    // T16 [Adversarial]: Violated tie-line conservation rejected
    {
        auto bad = agc3.traj_agc;
        bad.tie_flow_mw[0][200] += 2.5;
        const auto rep = oracle_v11::verify_multiarea_agc_trajectory(agc3.sys_agc, bad);
        check(!rep.all_ok && !rep.tie_conservation_ok,
              "T16 [Adversarial]: Broken tie-line power conservation rejected");
    }

    // T17 [Adversarial]: Spoofed reported_min_nadir_hz rejected
    {
        auto bad = agc2.traj_agc;
        bad.reported_min_nadir_hz = 59.99;
        const auto rep = oracle_v11::verify_multiarea_agc_trajectory(agc2.sys_agc, bad);
        check(!rep.all_ok && !rep.metrics_exact_ok,
              "T17 [Adversarial]: Spoofed reported_min_nadir_hz rejected");
    }

    // T18 [Adversarial]: AGC enabled with K_I = 0 (no steady-state restoration) rejected
    {
        auto sys_no_ki = make_2area_agc_system(true, 100.0);
        for (auto& a : sys_no_ki.areas) a.K_I = 0.0;
        const auto tr = solve_v22_multiarea_agc(sys_no_ki);
        const auto rep = oracle_v11::verify_multiarea_agc_trajectory(sys_no_ki, tr);
        check(!rep.all_ok && !rep.ss_freq_restored_ok && !rep.ss_ace_zero_ok,
              "T18 [Adversarial]: Zero-gain AGC failing steady-state restoration rejected");
    }

    // T19 [Adversarial]: Extreme 500 MW load step breaching NERC BAL-001 nadir (< 59.5 Hz) rejected
    {
        auto sys_big = make_2area_agc_system(true, 500.0);
        const auto tr = solve_v22_multiarea_agc(sys_big);
        const auto rep = oracle_v11::verify_multiarea_agc_trajectory(sys_big, tr);
        check(!rep.all_ok && !rep.nadir_nerc_ok && rep.verified_min_nadir_hz < 59.5,
              "T19 [Adversarial]: Extreme load step breaching NERC BAL-001 nadir rejected");
    }

    // T20 [Adversarial]: Mismatched droop vs AGC comparison parameters rejected
    {
        auto sys_mod = agc2.sys_agc;
        sys_mod.areas[0].H_s += 1.0;
        const auto tr_mod = solve_v22_multiarea_agc(sys_mod);
        const auto rep = oracle_v11::verify_multiarea_agc_comparison(
            agc2.sys_droop, agc2.traj_droop, sys_mod, tr_mod);
        check(!rep.all_ok && !rep.systems_consistent,
              "T20 [Adversarial]: Mismatched droop/AGC system parameters rejected");
    }

    std::cout << "\n=== Summary: " << g_pass << " PASSED, " << g_fail << " FAILED ===\n";
    return (g_fail == 0) ? 0 : 1;
}
