// ============================================================================
// NorthStar-Grid v7.0.0 — Adversarial Unit Tests for Frozen v7 Oracle
// Tests 16 adversarial & positive cases for:
//   - Wide-Area Small-Signal Modal Stability & PSS Optimizer (v13):
//     exact right/left eigen residuals (< 1e-12), trace conservation,
//     damping ratio formula, participation factor normalization (sum=1),
//     PSS stabilization of Kundur 2-Area (4-Gen) & New England 39-Bus (10-Gen).
//   - IEEE Std 738 Dynamic Line Rating & Thermal-Constrained AC-OPF (v14):
//     exact steady-state heat balance (< 1e-12 W/m), RK4 transient thermal
//     energy conservation, AVX2+OpenMP sweep parity, IEEE-14/30 DLR AC-OPF
//     with Tc <= T_max and AC Kirchhoff < 1e-11 p.u.
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v7_oracle.hpp"
#include "../solvers/v13_modal_stability.hpp"
#include "../solvers/v14_ieee738_dlr_opf.hpp"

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
    std::cout << "=== NorthStar-Grid v7.0.0 Adversarial v7 Oracle Tests ===\n";

    // ------------------------------------------------------------------------
    // Part A: Small-Signal Modal Stability & PSS Optimizer (T01..T08)
    // ------------------------------------------------------------------------
    const auto kundur = make_kundur_2area_4gen();
    const auto k_opt = optimize_v13_pss_damping(kundur);

    // T01: Valid Kundur 2-Area 4-Gen modal analysis + PSS optimization accepted
    {
        const auto& rep = k_opt.oracle_report;
        std::cout << std::fixed << std::setprecision(4)
                  << "    [info] Kundur 4-Gen: f_ia=" << rep.before_report.critical_interarea_freq_hz
                  << " Hz, zeta=" << (100.0 * rep.before_report.critical_interarea_damping)
                  << "% -> min_osc_zeta=" << (100.0 * rep.after_report.min_oscillatory_damping)
                  << "%, K_pss=" << k_opt.best_K_pss
                  << ", r_res=" << std::scientific << std::setprecision(2)
                  << std::max(rep.before_report.max_right_residual, rep.after_report.max_right_residual)
                  << ", l_res=" << std::max(rep.before_report.max_left_residual, rep.after_report.max_left_residual)
                  << ", part_sum_err=" << rep.after_report.max_participation_sum_err << "\n";
        check(rep.all_ok &&
              rep.before_report.max_right_residual < 1e-12 &&
              rep.after_report.max_right_residual < 1e-12 &&
              rep.after_report.max_left_residual < 1e-12 &&
              rep.after_report.max_participation_sum_err < 1e-12 &&
              rep.before_report.critical_interarea_damping < 0.05 &&
              rep.after_report.min_oscillatory_damping >= 0.15,
              "T01: Kundur 2-Area 4-Gen modal + PSS stabilization accepted (< 1e-12, zeta >= 15%)");
    }

    // T02: Valid New England 39-Bus 10-Gen modal analysis + PSS optimization accepted
    {
        const auto ne39 = make_new_england_39bus_10gen();
        const auto ne_opt = optimize_v13_pss_damping(ne39);
        const auto& rep = ne_opt.oracle_report;
        std::cout << std::fixed << std::setprecision(4)
                  << "    [info] NewEngland 10-Gen: f_ia=" << rep.before_report.critical_interarea_freq_hz
                  << " Hz, zeta=" << (100.0 * rep.before_report.critical_interarea_damping)
                  << "% -> min_osc_zeta=" << (100.0 * rep.after_report.min_oscillatory_damping)
                  << "%, r_res=" << std::scientific << std::setprecision(2)
                  << rep.after_report.max_right_residual
                  << ", speedup=" << std::fixed << std::setprecision(2)
                  << ne_opt.eigen_speedup_x << "x\n";
        check(rep.all_ok &&
              rep.after_report.max_right_residual < 1e-12 &&
              rep.after_report.max_left_residual < 1e-12 &&
              rep.before_report.critical_interarea_damping < 0.05 &&
              rep.after_report.min_oscillatory_damping >= 0.15,
              "T02: New England 39-Bus 10-Gen modal + PSS stabilization accepted (< 1e-12, zeta >= 15%)");
    }

    // T03: Perturbed eigenvalue rejected
    {
        ModalSolution bad = k_opt.sol_after;
        bad.modes[0].lambda += std::complex<double>(1e-5, 0.0);
        bad.modes[0].sigma = bad.modes[0].lambda.real();
        auto rep = oracle_v7::verify_modal_solution(k_opt.sys_after, bad);
        check(!rep.all_ok && !rep.eigen_residual_ok,
              "T03: Perturbed eigenvalue (+1e-5) rejected by frozen v7 oracle");
    }

    // T04: Perturbed right eigenvector rejected
    {
        ModalSolution bad = k_opt.sol_after;
        bad.modes[0].right_vec[0] += std::complex<double>(1e-4, 0.0);
        auto rep = oracle_v7::verify_modal_solution(k_opt.sys_after, bad);
        check(!rep.all_ok && !rep.eigen_residual_ok,
              "T04: Perturbed right eigenvector rejected by frozen v7 oracle");
    }

    // T05: Perturbed left eigenvector / broken biorthogonality rejected
    {
        ModalSolution bad = k_opt.sol_after;
        bad.modes[0].left_vec[1] += std::complex<double>(1e-4, 0.0);
        auto rep = oracle_v7::verify_modal_solution(k_opt.sys_after, bad);
        check(!rep.all_ok && !rep.eigen_residual_ok,
              "T05: Perturbed left eigenvector rejected by frozen v7 oracle");
    }

    // T06: Forged damping ratio rejected
    {
        ModalSolution bad = k_opt.sol_after;
        bad.modes[0].damping_ratio += 1e-4;
        auto rep = oracle_v7::verify_modal_solution(k_opt.sys_after, bad);
        check(!rep.all_ok && !rep.damping_formula_ok,
              "T06: Forged damping ratio rejected by frozen v7 oracle");
    }

    // T07: Forged participation factor (sum != 1) rejected
    {
        ModalSolution bad = k_opt.sol_after;
        bad.modes[0].participation[0] += 0.05;
        auto rep = oracle_v7::verify_modal_solution(k_opt.sys_after, bad);
        check(!rep.all_ok && !rep.participation_ok,
              "T07: Unnormalized participation factors rejected by frozen v7 oracle");
    }

    // T08: Insufficient PSS damping (zeta < 0.15) rejected
    {
        auto rep = oracle_v7::verify_pss_stabilization(
            k_opt.sys_before, k_opt.sol_before, k_opt.sys_before, k_opt.sol_before);
        check(!rep.all_ok && !rep.after_well_damped,
              "T08: Unstabilized system (zeta < 0.15) rejected by PSS oracle");
    }

    // ------------------------------------------------------------------------
    // Part B: IEEE 738 DLR Electro-Thermal & Thermal AC-OPF (T09..T16)
    // ------------------------------------------------------------------------
    ConductorParams drake;
    WeatherCondition hot_calm;
    hot_calm.t_ambient_c = 40.0;
    hot_calm.wind_speed_m_s = 0.61;
    hot_calm.wind_angle_rad = 0.5 * oracle_v7::PI;
    hot_calm.solar_irradiance_w_m2 = 1000.0;

    WeatherCondition cool_breezy;
    cool_breezy.t_ambient_c = 22.0;
    cool_breezy.wind_speed_m_s = 3.0;
    cool_breezy.wind_angle_rad = 0.5 * oracle_v7::PI;
    cool_breezy.solar_irradiance_w_m2 = 500.0;

    // T09: Valid IEEE 738 steady-state ampacity & NR temperature solver
    {
        const auto ss_stat = solve_v14_dlr_steady_ampacity(drake, hot_calm, 75.0);
        const auto ss_dlr  = solve_v14_dlr_steady_ampacity(drake, cool_breezy, 75.0);
        const auto ss_nr   = solve_v14_dlr_steady_temp_nr(drake, cool_breezy, ss_dlr.ampacity_a);
        const auto r1 = oracle_v7::verify_dlr_steady_state(drake, hot_calm, ss_stat);
        const auto r2 = oracle_v7::verify_dlr_steady_state(drake, cool_breezy, ss_nr);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] Drake 795 kcmil: I_static=" << ss_stat.ampacity_a
                  << " A, I_dlr=" << ss_dlr.ampacity_a
                  << " A (+" << (100.0 * (ss_dlr.ampacity_a - ss_stat.ampacity_a) / ss_stat.ampacity_a)
                  << "%), NR Tc=" << std::setprecision(6) << ss_nr.conductor_temp_c
                  << " C, heat_res=" << std::scientific << std::setprecision(2)
                  << r2.heat_balance_residual_w_m << " W/m\n";
        check(r1.all_ok && r2.all_ok &&
              r1.heat_balance_residual_w_m < 1e-12 &&
              r2.heat_balance_residual_w_m < 1e-12 &&
              std::abs(ss_nr.conductor_temp_c - 75.0) < 1e-10,
              "T09: IEEE 738 Drake steady-state ampacity & NR temp accepted (< 1e-12 W/m)");
    }

    // T10: Forged ampacity (+5 A) violating IEEE 738 heat balance rejected
    {
        auto bad = solve_v14_dlr_steady_ampacity(drake, hot_calm, 75.0);
        bad.ampacity_a += 5.0;
        const auto rep = oracle_v7::verify_dlr_steady_state(drake, hot_calm, bad);
        check(!rep.all_ok && !rep.heat_balance_ok,
              "T10: Forged IEEE 738 ampacity (+5 A) rejected by frozen v7 oracle");
    }

    // T11: Valid RK4 transient thermal step response accepted
    const auto tr = solve_v14_dlr_transient_rk4(drake, hot_calm, 600.0, 900.0, 600.0, 1.0);
    {
        const auto rep = oracle_v7::verify_dlr_transient(drake, hot_calm, tr);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] RK4 transient 600A->900A (600s): Tc "
                  << tr.temp_c.front() << " -> " << tr.temp_c.back()
                  << " C, max_err=" << std::scientific << std::setprecision(2) << rep.max_temp_err_c
                  << " C, rel_E_err=" << rep.rel_energy_err << "\n";
        check(rep.all_ok && rep.max_temp_err_c < 1e-6 && rep.rel_energy_err < 1e-6,
              "T11: RK4 transient thermal ODE trajectory & energy conservation accepted");
    }

    // T12: Tampered transient thermal trajectory rejected
    {
        auto bad = tr;
        bad.temp_c.back() += 0.5;
        const auto rep = oracle_v7::verify_dlr_transient(drake, hot_calm, bad);
        check(!rep.all_ok && !rep.trajectory_ok,
              "T12: Tampered transient thermal trajectory (+0.5 C) rejected");
    }

    // T13: AVX2 + OpenMP corridor DLR sweep matches scalar baseline
    {
        const auto sw = benchmark_v14_dlr_corridor_sweep(16384);
        std::cout << std::fixed << std::setprecision(3)
                  << "    [info] AVX2+OMP DLR sweep (16384): scalar=" << sw.scalar_ms
                  << " ms, avx2_omp=" << sw.avx2_omp_ms << " ms ("
                  << std::setprecision(2) << sw.speedup_x << "x), max_diff="
                  << std::scientific << sw.max_abs_diff_a << " A\n";
        check(sw.max_abs_diff_a < 1e-11 && sw.mean_ampacity_a > 700.0,
              "T13: AVX2+OpenMP corridor DLR sweep matches scalar (< 1e-11 A)");
    }

    // T14: Valid IEEE-14 & IEEE-30 DLR-coupled AC-OPF accepted
    const auto prob30 = make_ieee30_dlr_problem();
    const auto sol30 = solve_v14_dlr_ac_opf(prob30);
    {
        const auto prob14 = make_ieee14_dlr_problem();
        const auto sol14 = solve_v14_dlr_ac_opf(prob14);
        const auto rep14 = oracle_v7::verify_dlr_ac_opf(prob14, sol14);
        const auto rep30 = oracle_v7::verify_dlr_ac_opf(prob30, sol30);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] IEEE-14 DLR OPF: $" << rep14.static_cost_per_hr << " -> $"
                  << rep14.dlr_cost_per_hr << "/hr (-" << rep14.cost_savings_pct
                  << "%), max_Tc=" << rep14.max_conductor_temp_c
                  << " C, pf_mis=" << std::scientific << rep14.dlr_kirchhoff_mismatch_pu << "\n"
                  << std::fixed << std::setprecision(2)
                  << "    [info] IEEE-30 DLR OPF: $" << rep30.static_cost_per_hr << " -> $"
                  << rep30.dlr_cost_per_hr << "/hr (-" << rep30.cost_savings_pct
                  << "%), max_Tc=" << rep30.max_conductor_temp_c
                  << " C, pf_mis=" << std::scientific << rep30.dlr_kirchhoff_mismatch_pu << "\n";
        check(rep14.all_ok && rep30.all_ok &&
              rep14.dlr_kirchhoff_mismatch_pu < 1e-11 &&
              rep30.dlr_kirchhoff_mismatch_pu < 1e-11 &&
              rep14.max_conductor_temp_c <= 75.0 + 1e-6 &&
              rep30.max_conductor_temp_c <= 75.0 + 1e-6,
              "T14: IEEE-14 & IEEE-30 DLR-coupled AC-OPF accepted (Tc <= 75C, AC < 1e-11)");
    }

    // T15: Inflated DLR rating beyond IEEE 738 limit rejected
    {
        auto bad = sol30;
        bad.dlr_grid.branches[0].rate_a_mva *= 1.5;
        const auto rep = oracle_v7::verify_dlr_ac_opf(prob30, bad);
        check(!rep.all_ok && !rep.ieee738_ratings_ok,
              "T15: Inflated DLR branch rating beyond IEEE 738 limit rejected");
    }

    // T16: Tampered conductor temperature / broken AC Kirchhoff rejected
    {
        auto bad = sol30;
        bad.dlr_conductor_temp_c[0] -= 5.0; // Falsified conductor temperature report
        const auto rep = oracle_v7::verify_dlr_ac_opf(prob30, bad);
        check(!rep.all_ok && !rep.conductor_temp_ok,
              "T16: Falsified conductor temperature report rejected by frozen v7 oracle");
    }

    std::cout << "\n=== v7 Oracle Tests: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
