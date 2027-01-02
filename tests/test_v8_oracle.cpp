// ============================================================================
// NorthStar-Grid v8.0.0 — Adversarial Unit Tests for Frozen v8 Oracle
// Tests 18 positive & adversarial cases for:
//   - AI Data-Center Microgrid & BESS Co-Optimization (v15):
//     exact 24h power balance (< 1e-11 MW), BESS SoC recurrence (< 1e-11 MWh),
//     cyclic SoC, generator ramp limits, anti-simultaneous chg/dis, exact cost
//     & peak-grid-import audit, >= 15% cost & >= 20% peak reduction, 64-scenario
//     OpenMP sweep parity.
//   - Grid-Forming Virtual Synchronous Machine (GFM-VSM) Stability (v16):
//     fine-step reference RK4 trajectory match (< 1e-9 Hz), GFM-VSM grid-code
//     compliance (f_nadir >= 59.55 Hz, |RoCoF| <= 1.0 Hz/s), GFL low-inertia
//     collapse (< 59.20 Hz), adversarial trajectory/RoCoF/metric/NaN rejection,
//     64-point OpenMP (H_v, D_v) stability-map sweep parity.
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../oracle/grid_v8_oracle.hpp"
#include "../solvers/v15_microgrid_bess.hpp"
#include "../solvers/v16_gfm_vsm_stability.hpp"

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
    std::cout << "=== NorthStar-Grid v8.0.0 Adversarial v8 Oracle Tests ===\n";

    // ------------------------------------------------------------------------
    // Part A: AI Data-Center Microgrid & BESS Co-Optimization (T01..T09)
    // ------------------------------------------------------------------------
    const auto prob = make_ai_dc_100mw_microgrid();
    const auto sol = solve_v15_microgrid_bess(prob);
    const auto rep = oracle_v8::verify_microgrid_bess(prob, sol);

    // T01: Valid 100 MW AI DC Microgrid + BESS optimization accepted
    {
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] v15 AI-DC Microgrid: Naive $" << rep.naive_total_cost_usd
                  << " (peak " << rep.naive_peak_grid_mw << " MW) -> Opt $"
                  << rep.verified_total_cost_usd << " (peak " << rep.verified_peak_grid_mw
                  << " MW) | cost -" << rep.cost_savings_pct << "%, peak -"
                  << rep.peak_reduction_pct << "% | pb_err="
                  << std::scientific << rep.max_power_balance_err_mw
                  << " MW, soc_err=" << rep.max_soc_err_mwh << " MWh\n";
        check(rep.all_ok &&
              rep.max_power_balance_err_mw < 1e-11 &&
              rep.max_soc_err_mwh < 1e-11 &&
              rep.cost_savings_pct >= 15.0 &&
              rep.peak_reduction_pct >= 20.0,
              "T01: v15 AI-DC 100 MW Microgrid+BESS accepted (< 1e-11, >= 15% cost, >= 20% peak)");
    }

    // T02: Adversarial power-balance violation rejected
    {
        MicrogridBessSolution bad = sol;
        bad.P_grid_mw[14] += 1e-6;
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.power_balance_ok,
              "T02: Adversarial nodal power-balance violation (+1e-6 MW) rejected");
    }

    // T03: Adversarial BESS SoC recurrence cheating rejected
    {
        MicrogridBessSolution bad = sol;
        bad.E_soc_mwh[12] += 0.5;
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.soc_recurrence_ok,
              "T03: Adversarial BESS SoC recurrence cheating (+0.5 MWh) rejected");
    }

    // T04: Adversarial simultaneous charge/discharge cheating rejected
    {
        MicrogridBessSolution bad = sol;
        bad.P_chg_mw[10] += 2.0;
        bad.P_dis_mw[10] += 2.0;
        // Recompute E_soc so SoC recurrence passes while simultaneous chg/dis fails
        for (int t = 0; t < prob.horizon_hours; ++t) {
            bad.E_soc_mwh[t + 1] =
                bad.E_soc_mwh[t] + prob.eta_c * bad.P_chg_mw[t] - bad.P_dis_mw[t] / prob.eta_d;
        }
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.no_simultaneous_chg_dis_ok,
              "T04: Adversarial simultaneous BESS charge/discharge cheating rejected");
    }

    // T05: Adversarial cyclic end-of-day SoC violation rejected
    {
        MicrogridBessSolution bad = sol;
        // Force extra discharge at hour 23 to drop E(24) below E(0)
        bad.P_chg_mw[23] = 0.0;
        bad.P_dis_mw[23] = 20.0;
        bad.P_grid_mw[23] = std::max(0.0, prob.P_load_mw[23] - bad.P_solar_used_mw[23] -
                                          bad.P_gas_mw[23] - bad.P_dis_mw[23]);
        bad.E_soc_mwh[24] = bad.E_soc_mwh[23] - bad.P_dis_mw[23] / prob.eta_d;
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.cyclic_soc_ok,
              "T05: Adversarial cyclic end-of-day SoC violation (E(24) < E(0)) rejected");
    }

    // T06: Adversarial generator ramp-rate violation rejected
    {
        MicrogridBessSolution bad = sol;
        bad.P_gas_mw[0] = std::min(prob.P_gas_max_mw, prob.P_gas_init_mw + prob.R_gas_mw_hr + 5.0);
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.ramp_limits_ok,
              "T06: Adversarial gas generator ramp-rate violation rejected");
    }

    // T07: Adversarial SoC bound violation rejected
    {
        MicrogridBessSolution bad = sol;
        bad.E_soc_mwh[8] = prob.E_max_mwh + 1.0;
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.bounds_ok,
              "T07: Adversarial BESS SoC upper-bound violation rejected");
    }

    // T08: Adversarial misreported cost / peak-grid-import claim rejected
    {
        MicrogridBessSolution bad = sol;
        bad.reported_total_cost_usd -= 100.0;
        const auto r = oracle_v8::verify_microgrid_bess(prob, bad);
        check(!r.all_ok && !r.cost_and_peak_exact_ok,
              "T08: Adversarial misreported total cost rejected");
    }

    // T09: 4-Core OpenMP 64-scenario sensitivity sweep parity & 64/64 oracle pass
    {
        const auto sw = benchmark_v15_scenario_sweep(prob, 64, 4);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] v15 64-Scenario Sweep: " << sw.serial_ms << " -> "
                  << sw.omp_ms << " ms (" << sw.speedup_x << "x), passed="
                  << sw.scenarios_oracle_passed << "/" << sw.num_scenarios
                  << ", diff=$" << std::scientific << sw.max_cost_diff_usd << "\n";
        check(sw.scenarios_oracle_passed == 64 &&
              sw.max_cost_diff_usd < 1e-9,
              "T09: v15 64-scenario OpenMP sweep matches serial (< 1e-9) & 64/64 oracle PASS");
    }

    // ------------------------------------------------------------------------
    // Part B: GFM-VSM vs GFL Frequency-Stability Oracle Tests (T10..T18)
    // ------------------------------------------------------------------------
    const auto study = run_v16_gfm_vs_gfl_study();

    // T10: Valid GFM-VSM trajectory accepted
    {
        const auto& r = study.oracle_report.gfm_report;
        std::cout << std::fixed << std::setprecision(4)
                  << "    [info] v16 GFM-VSM (Hv=5.0s, Dv=25): nadir=" << r.verified_f_nadir_hz
                  << " Hz (t=" << r.verified_t_nadir_s << "s), max|RoCoF|="
                  << r.verified_max_abs_rocof_hz_s << " Hz/s, f_final=" << r.verified_f_final_hz
                  << " Hz (f_ss=" << r.analytic_f_ss_hz << " Hz), f_err="
                  << std::scientific << std::setprecision(2) << r.max_f_err_hz << " Hz\n";
        check(r.all_ok &&
              r.max_f_err_hz < 1e-9 &&
              r.verified_f_nadir_hz >= 59.55 &&
              r.verified_max_abs_rocof_hz_s <= 1.0,
              "T10: v16 GFM-VSM (Hv=5s, Dv=25) accepted (< 1e-9 Hz, nadir >= 59.55 Hz, |RoCoF| <= 1.0 Hz/s)");
    }

    // T11: Valid pure GFL low-inertia trajectory verified to collapse < 59.20 Hz
    {
        const auto& r = study.oracle_report.gfl_report;
        std::cout << std::fixed << std::setprecision(4)
                  << "    [info] v16 GFL (Heff=1.2s): nadir=" << r.verified_f_nadir_hz
                  << " Hz (t=" << r.verified_t_nadir_s << "s), max|RoCoF|="
                  << r.verified_max_abs_rocof_hz_s << " Hz/s, f_final=" << r.verified_f_final_hz
                  << " Hz, f_err=" << std::scientific << std::setprecision(2) << r.max_f_err_hz << " Hz\n";
        check(r.all_ok &&
              r.max_f_err_hz < 1e-9 &&
              r.verified_f_nadir_hz < 59.20 &&
              r.gfl_collapse_verified,
              "T11: v16 pure GFL low-inertia collapse (< 59.20 Hz) verified (< 1e-9 Hz)");
    }

    // T12: Combined GFM-VSM vs GFL comparison passes
    {
        check(study.oracle_report.all_ok &&
              study.oracle_report.gfl_violates_nadir &&
              study.oracle_report.gfm_meets_grid_code,
              "T12: v16 combined GFM-VSM vs GFL comparison passes frozen v8 oracle");
    }

    // T13: Adversarial fake/smoothed frequency trajectory rejected
    {
        GfmVsmTrajectory bad = study.traj_gfm;
        bad.f_coi_hz[100] += 0.01;
        const auto r = oracle_v8::verify_gfm_vsm_trajectory(study.sys_gfm, bad);
        check(!r.all_ok && !r.trajectory_match_ok,
              "T13: Adversarial perturbed frequency trajectory (+0.01 Hz) rejected");
    }

    // T14: Adversarial tampered RoCoF trace rejected
    {
        GfmVsmTrajectory bad = study.traj_gfm;
        for (double& v : bad.rocof_hz_s) v *= 0.5;
        const auto r = oracle_v8::verify_gfm_vsm_trajectory(study.sys_gfm, bad);
        check(!r.all_ok && !r.trajectory_match_ok,
              "T14: Adversarial scaled RoCoF trajectory rejected");
    }

    // T15: Adversarial misreported nadir summary metric rejected
    {
        GfmVsmTrajectory bad = study.traj_gfm;
        bad.reported_f_nadir_hz = 59.95;
        const auto r = oracle_v8::verify_gfm_vsm_trajectory(study.sys_gfm, bad);
        check(!r.all_ok && !r.metrics_match_ok,
              "T15: Adversarial fake reported frequency nadir rejected");
    }

    // T16: Under-tuned GFM-VSM violating grid code rejected by oracle
    {
        const auto weak_sys = make_ibr70_gfm_vsm_system(0.5, 5.0);
        const auto weak_traj = solve_v16_gfm_vsm_rk4(weak_sys);
        const auto r = oracle_v8::verify_gfm_vsm_trajectory(weak_sys, weak_traj);
        check(r.trajectory_match_ok && !r.all_ok &&
              (!r.grid_code_nadir_ok || !r.grid_code_rocof_ok),
              "T16: Under-tuned GFM-VSM (Hv=0.5s, Dv=5) rejected for grid-code violation");
    }

    // T17: NaN injection into trajectory rejected
    {
        GfmVsmTrajectory bad = study.traj_gfm;
        bad.f_coi_hz[50] = std::numeric_limits<double>::quiet_NaN();
        const auto r = oracle_v8::verify_gfm_vsm_trajectory(study.sys_gfm, bad);
        check(!r.all_ok && !r.valid_finite,
              "T17: Adversarial NaN trajectory injection rejected");
    }

    // T18: 4-Core OpenMP 64-point (H_v, D_v) stability map sweep parity
    {
        const auto sm = benchmark_v16_stability_map_sweep(4);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] v16 64-Point (Hv, Dv) Map: " << sm.serial_ms << " -> "
                  << sm.omp_ms << " ms (" << sm.speedup_x << "x), grid_code_pass="
                  << sm.grid_code_pass_count << "/" << sm.num_points
                  << ", diff=" << std::scientific << sm.max_nadir_diff_hz << " Hz\n";
        check(sm.num_points == 64 &&
              sm.max_nadir_diff_hz < 1e-12 &&
              sm.grid_code_pass_count > 0 &&
              sm.grid_code_pass_count < 64,
              "T18: v16 64-point OpenMP (Hv, Dv) stability map parity (< 1e-12 Hz) & boundary verified");
    }

    std::cout << "=== v8 Oracle Tests: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
