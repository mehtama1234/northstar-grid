// ============================================================================
// NorthStar-Grid v10.0.0 — Adversarial & Physics Oracle Test Suite (v19 & v20)
// 20 positive + adversarial tests compiled under ASan+UBSan with -Werror
// ============================================================================

#include "../oracle/grid_v10_oracle.hpp"
#include "../solvers/v19_ac_opf_lmp.hpp"
#include "../solvers/v20_short_circuit_faults.hpp"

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
    std::cout << "=== NorthStar-Grid v10.0.0 Adversarial & Physics Oracle Suite (20 Tests) ===\n";

    // ========================================================================
    // Part A: v19 AC-OPF LMP Decomposition & FTR Revenue Adequacy
    // ========================================================================
    const auto p14 = make_ieee14_congested_lmp_problem();
    const auto s14 = solve_v19_ac_opf_lmp(p14);
    const auto r14 = oracle_v10::verify_ac_opf_lmp(p14, s14);

    check(r14.all_ok &&
              r14.ac_max_mismatch_pu < 1e-11 &&
              r14.max_lmp_sum_err < 1e-10 &&
              r14.max_lmp_oracle_err < 1e-10 &&
              r14.max_kkt_stationarity_err < 1e-8 &&
              r14.binding_thermal_lines >= 1 &&
              r14.verified_merchandising_surplus_hr > 0.0,
          "T01: v19 IEEE-14 Congested AC-OPF LMP passes frozen v10 oracle (KKT<1e-8, FTR>0)");

    const auto p30 = make_ieee30_congested_lmp_problem();
    const auto s30 = solve_v19_ac_opf_lmp(p30);
    const auto r30 = oracle_v10::verify_ac_opf_lmp(p30, s30);

    check(r30.all_ok &&
              r30.ac_max_mismatch_pu < 1e-11 &&
              r30.max_lmp_sum_err < 1e-10 &&
              r30.max_lmp_oracle_err < 1e-10 &&
              r30.max_kkt_stationarity_err < 1e-8 &&
              r30.binding_thermal_lines >= 1 &&
              r30.verified_merchandising_surplus_hr > 0.0,
          "T02: v19 IEEE-30 Congested AC-OPF LMP passes frozen v10 oracle (KKT<1e-8, FTR>0)");

    // T03: Uncongested IEEE-14 AC-OPF LMP (pure energy + marginal loss)
    {
        LmpOpfProblem p_unc;
        p_unc.name = "IEEE-14-Uncongested-LMP";
        p_unc.grid = data::make_ieee14();
        for (auto& br : p_unc.grid.branches) br.rate_a_mva = 0.0;
        p_unc.require_congestion = false;
        const auto s_unc = solve_v19_ac_opf_lmp(p_unc);
        const auto r_unc = oracle_v10::verify_ac_opf_lmp(p_unc, s_unc);
        double max_abs_cong = 0.0;
        for (double c : s_unc.lmp_congestion) max_abs_cong = std::max(max_abs_cong, std::abs(c));
        check(r_unc.all_ok && r_unc.binding_thermal_lines == 0 &&
                  max_abs_cong < 1e-12 && r_unc.max_kkt_stationarity_err < 1e-8,
              "T03: v19 Uncongested IEEE-14 AC-OPF LMP exact (cong=0, KKT<1e-8)");
    }

    // T04: 4-Core OpenMP 64-Load-Level LMP Price-Duration Sweep
    {
        const int threads = omp_get_max_threads();
        const auto sw = benchmark_v19_lmp_sweep(64, threads);
        check(sw.levels_oracle_passed == 64 && sw.max_lmp_diff < 1e-11 && sw.speedup_x > 1.0,
              "T04: v19 64-Load-Level OpenMP LMP sweep 64/64 PASS & deterministic");
    }

    // T05 (Adversarial): Fake/spoofed LMP total rejected
    {
        auto bad = s30;
        bad.lmp_total[5] += 1.5;
        const auto rep = oracle_v10::verify_ac_opf_lmp(p30, bad);
        check(!rep.all_ok && !rep.lmp_decomp_ok,
              "T05 [Adversarial]: Spoofed lmp_total rejected by frozen v10 oracle");
    }

    // T06 (Adversarial): Fake congestion/loss split (sum preserved!) rejected
    {
        auto bad = s30;
        bad.lmp_congestion[3] += 0.75;
        bad.lmp_loss[3] -= 0.75;
        const auto rep = oracle_v10::verify_ac_opf_lmp(p30, bad);
        check(!rep.all_ok && !rep.lmp_decomp_ok && rep.max_cong_oracle_err > 0.5,
              "T06 [Adversarial]: Spoofed cong/loss split (same sum) rejected via J_PF^T");
    }

    // T07 (Adversarial): Broken KKT stationarity (suboptimal dispatch with valid AC PF) rejected
    {
        auto bad_grid = p14.grid;
        bad_grid.gens[1].pg_mw = s14.pf_sol.Pg_mw[1] + 8.0;
        bad_grid.gens[2].pg_mw = s14.pf_sol.Pg_mw[2];
        bad_grid.gens[3].pg_mw = s14.pf_sol.Pg_mw[3];
        bad_grid.gens[4].pg_mw = s14.pf_sol.Pg_mw[4];
        auto pf_sub = solve_v1_sparse_nr(bad_grid, NRConfig{30, 1e-13, false});
        OracleOptions ro;
        ro.enforce_voltage_bounds = false;
        ro.enforce_gen_bounds = false;
        ro.enforce_thermal_limits = false;
        const auto r0 = oracle::verify(bad_grid, pf_sub, ro);
        pf_sub.Pg_mw = r0.resolved_Pg_mw;
        pf_sub.Qg_mvar = r0.resolved_Qg_mvar;

        auto bad = s14;
        bad.pf_sol = pf_sub;
        const auto rep = oracle_v10::verify_ac_opf_lmp(p14, bad);
        check(!rep.all_ok && !rep.kkt_stationarity_ok,
              "T07 [Adversarial]: Suboptimal dispatch (broken KKT stationarity) rejected");
    }

    // T08 (Adversarial): Negative thermal dual rejected
    {
        auto bad = s30;
        bad.mu_line_from[0] = -2.0;
        const auto rep = oracle_v10::verify_ac_opf_lmp(p30, bad);
        check(!rep.all_ok && !rep.thermal_duals_ok,
              "T08 [Adversarial]: Negative thermal dual mu < 0 rejected");
    }

    // T09 (Adversarial): Broken complementary slackness on uncongested branch rejected
    {
        auto bad = s30;
        int uncongested = -1;
        for (size_t l = 0; l < p30.grid.branches.size(); ++l) {
            if (s30.mu_line_from[l] == 0.0 && s30.mu_line_to[l] == 0.0 &&
                p30.grid.branches[l].rate_a_mva > 0.0) {
                uncongested = static_cast<int>(l);
                break;
            }
        }
        if (uncongested >= 0) bad.mu_line_from[uncongested] = 5.0;
        const auto rep = oracle_v10::verify_ac_opf_lmp(p30, bad);
        check(uncongested >= 0 && !rep.all_ok && !rep.thermal_duals_ok,
              "T09 [Adversarial]: Non-zero dual on uncongested branch (comp. slackness) rejected");
    }

    // T10 (Adversarial): Spoofed / negative merchandising surplus rejected
    {
        auto bad = s30;
        bad.reported_merchandising_surplus = -10.0;
        const auto rep = oracle_v10::verify_ac_opf_lmp(p30, bad);
        check(!rep.all_ok && !rep.ftr_adequate_ok,
              "T10 [Adversarial]: Spoofed negative merchandising surplus rejected");
    }

    // T11 (Adversarial): NaN injection in LMP rejected
    {
        auto bad = s14;
        bad.lmp_total[0] = std::numeric_limits<double>::quiet_NaN();
        const auto rep = oracle_v10::verify_ac_opf_lmp(p14, bad);
        check(!rep.all_ok && !rep.valid_finite,
              "T11 [Adversarial]: NaN in lmp_total rejected");
    }

    // ========================================================================
    // Part B: v20 IEC 60909 Symmetrical-Component 3-Phase Short-Circuit Faults
    // ========================================================================
    const auto sc14_p = make_ieee14_short_circuit_problem();
    const auto sc14_s = solve_v20_short_circuit(sc14_p);
    const auto sc14_r = oracle_v10::verify_short_circuit(sc14_p, sc14_s);

    check(sc14_r.all_ok &&
              sc14_r.total_faults_checked == 56 &&
              sc14_r.faults_passed == 56 &&
              sc14_r.max_zbus_inv_err < 1e-12 &&
              sc14_r.max_abc_i_err_pu < 1e-11 &&
              sc14_r.max_abc_v_err_pu < 1e-11 &&
              sc14_r.max_bolted_boundary_err_pu < 1e-11 &&
              sc14_r.breaker_violations == 0,
          "T12: v20 IEEE-14 Short-Circuit (56 faults: 3PH/SLG/LL/DLG) passes frozen v10 oracle");

    const auto sc30_p = make_ieee30_short_circuit_problem();
    const auto sc30_s = solve_v20_short_circuit(sc30_p);
    const auto sc30_r = oracle_v10::verify_short_circuit(sc30_p, sc30_s);

    check(sc30_r.all_ok &&
              sc30_r.total_faults_checked == 120 &&
              sc30_r.faults_passed == 120 &&
              sc30_r.max_zbus_inv_err < 1e-12 &&
              sc30_r.max_abc_i_err_pu < 1e-11 &&
              sc30_r.max_abc_v_err_pu < 1e-11 &&
              sc30_r.max_bolted_boundary_err_pu < 1e-11 &&
              sc30_r.breaker_violations == 0,
          "T13: v20 IEEE-30 Short-Circuit (120 faults: 3PH/SLG/LL/DLG) passes frozen v10 oracle");

    // T14: Non-bolted impedance fault (Z_f = 0.05 + j0.10 p.u.) reduces fault current and passes oracle
    {
        auto p_zf = sc14_p;
        p_zf.z_fault_pu = std::complex<double>(0.05, 0.10);
        const auto s_zf = solve_v20_short_circuit(p_zf);
        const auto r_zf = oracle_v10::verify_short_circuit(p_zf, s_zf);
        check(r_zf.all_ok && r_zf.system_max_fault_ka < sc14_r.system_max_fault_ka,
              "T14: v20 Non-bolted fault (Zf=0.05+j0.10 p.u.) reduces current & passes oracle");
    }

    // T15: 4-Core OpenMP 64-topology fault sweep
    {
        const int threads = omp_get_max_threads();
        const auto sw = benchmark_v20_fault_sweep(64, threads);
        check(sw.topologies_oracle_passed == 64 && sw.max_ka_diff < 1e-12 && sw.speedup_x > 1.0,
              "T15: v20 64-Topology OpenMP fault sweep (7,680 faults) 64/64 PASS & deterministic");
    }

    // T16 (Adversarial): Wrong zero-sequence impedance Z0 rejected
    {
        auto bad = sc14_s;
        bad.Z0_dense[0] += std::complex<double>(0.0, 0.005);
        const auto rep = oracle_v10::verify_short_circuit(sc14_p, bad);
        check(!rep.all_ok && !rep.zbus_inverse_ok,
              "T16 [Adversarial]: Corrupted Z_bus^(0) rejected (||Y0*Z0 - I|| > 1e-12)");
    }

    // T17 (Adversarial): Broken fault boundary condition (non-zero V_a on bolted SLG) rejected
    {
        auto bad = sc14_s;
        // Index 1 is bus 0 SLG fault
        bad.faults[1].V_abc_pu[0] += std::complex<double>(0.05, 0.0);
        const auto rep = oracle_v10::verify_short_circuit(sc14_p, bad);
        check(!rep.all_ok && !rep.phase_voltages_ok && !rep.bolted_boundary_ok,
              "T17 [Adversarial]: Non-zero V_a on bolted SLG fault rejected");
    }

    // T18 (Adversarial): Spoofed breaker interrupting rating rejected
    {
        auto bad = sc30_s;
        bad.breakers[0].breaker_rating_ka = 63.0; // Problem specifies 31.5 kA
        bad.breakers[0].margin_ka = 63.0 - bad.breakers[0].max_fault_ka;
        bad.breakers[0].duty_pct = 100.0 * bad.breakers[0].max_fault_ka / 63.0;
        const auto rep = oracle_v10::verify_short_circuit(sc30_p, bad);
        check(!rep.all_ok && !rep.breaker_ratings_ok,
              "T18 [Adversarial]: Spoofed circuit-breaker rating rejected");
    }

    // T19 (Adversarial): Undersized circuit breaker flagged as inadequate
    {
        auto p_under = sc14_p;
        p_under.breaker_rating_ka[0] = 2.0; // Way below actual fault duty
        const auto s_under = solve_v20_short_circuit(p_under);
        const auto r_under = oracle_v10::verify_short_circuit(p_under, s_under);
        check(!r_under.all_ok && !r_under.all_breakers_adequate &&
                  r_under.breaker_violations >= 1 && r_under.breaker_ratings_ok,
              "T19 [Adversarial]: Undersized breaker (2 kA) detected & rejected");
    }

    // T20 (Adversarial): NaN injection in Z1_dense rejected
    {
        auto bad = sc14_s;
        bad.Z1_dense[0] = std::complex<double>(std::numeric_limits<double>::quiet_NaN(), 0.0);
        const auto rep = oracle_v10::verify_short_circuit(sc14_p, bad);
        check(!rep.all_ok && !rep.valid_finite,
              "T20 [Adversarial]: NaN in Z1_dense rejected");
    }

    std::cout << "\nSummary: " << g_pass << " passed, " << g_fail << " failed.\n";
    if (g_fail > 0) {
        std::cerr << "=== v10 ORACLE TEST SUITE FAILED ===\n";
        return 1;
    }
    std::cout << "=== ALL 20 NORTHSTAR-GRID v10.0.0 ORACLE TESTS PASSED ===\n";
    return 0;
}
