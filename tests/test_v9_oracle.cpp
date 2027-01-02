// ============================================================================
// NorthStar-Grid v9.0.0 — Adversarial Unit Tests for Frozen v9 Oracle
// Tests 18 positive & adversarial cases for:
//   - IEEE Std 519 Multi-Harmonic Power-Quality & Shunt Filter Optimizer (v17):
//     exact complex harmonic nodal balance ||Y_h V_h - I_h||_inf < 1e-12,
//     independent bus THD_V verification, unfiltered > 7% vs filtered < 2.5%
//     (< 5% IEEE 519), adversarial rejection of fake voltages, broken Kirchhoff
//     balance, spoofed THD, budget violations, NaN, and 64-scenario OpenMP sweep.
//   - Cold-Load Black-Start Grid Restoration Sequencer (v18):
//     IEEE-14 (6 steps) and IEEE-30 (8 steps) from 0 MW blackout to 100%
//     critical & total load, exact AC Kirchhoff < 1e-11 p.u. at every step,
//     [0.90, 1.10] p.u. voltage, <= 100% thermal, cranking-power budget, BFS
//     connectivity, adversarial rejection of disconnected islands, cranking
//     violations, AC mismatch, voltage violation, trips, incomplete restoration,
//     and 32-scenario OpenMP sweep.
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../oracle/grid_v9_oracle.hpp"
#include "../solvers/v17_harmonic_thd_filter.hpp"
#include "../solvers/v18_blackstart_restoration.hpp"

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
    std::cout << "=== NorthStar-Grid v9.0.0 Adversarial v9 Oracle Tests ===\n";

    // ------------------------------------------------------------------------
    // Part A: IEEE Std 519 Multi-Harmonic Power-Quality & Filter Oracle (T01..T09)
    // ------------------------------------------------------------------------
    const auto hprob = make_ieee30_ai_dc_harmonic_problem();
    const auto hsol = solve_v17_harmonic_thd_filter(hprob);
    const auto hrep = oracle_v9::verify_harmonic_thd(hprob, hsol);

    // T01: Valid IEEE-30 100 MW AI-DC multi-harmonic solution accepted
    {
        std::cout << std::fixed << std::setprecision(3)
                  << "    [info] v17 IEEE-30 Harmonics: Unfiltered max THD="
                  << hrep.verified_max_thd_unfiltered_pct << "% (bus "
                  << hrep.worst_bus_unfiltered << ", " << hrep.buses_violating_unfiltered
                  << " violating) -> Filtered max THD=" << hrep.verified_max_thd_filtered_pct
                  << "% (bus " << hrep.worst_bus_filtered << ", " << hrep.buses_violating_filtered
                  << " violating, -" << std::setprecision(1) << hrep.thd_reduction_pct
                  << "%) | Q_flt=" << hrep.verified_total_filter_mvar << " MVAr"
                  << " | res_u=" << std::scientific << std::setprecision(2)
                  << hrep.max_unfiltered_residual_pu
                  << ", res_f=" << hrep.max_filtered_residual_pu << "\n";
        check(hrep.all_ok &&
              hrep.verified_max_thd_unfiltered_pct > 7.0 &&
              hrep.verified_max_thd_filtered_pct < 2.5 &&
              hrep.buses_violating_filtered == 0 &&
              hrep.max_unfiltered_residual_pu < 1e-13 &&
              hrep.max_filtered_residual_pu < 1e-13 &&
              hrep.fundamental_pf_mismatch_pu < 1e-11,
              "T01: v17 IEEE-30 100 MW AI-DC harmonics accepted (>7% -> <2.5%, res <1e-13)");
    }

    // T02: Adversarial fake filtered voltage perturbation rejected
    {
        HarmonicSolution bad = hsol;
        bad.V_h_filtered[0][4] += std::complex<double>(1e-8, 0.0);
        const auto r = oracle_v9::verify_harmonic_thd(hprob, bad);
        check(!r.all_ok && !r.filtered_kirchhoff_ok,
              "T02: Adversarial fake filtered harmonic voltage (+1e-8 p.u.) rejected");
    }

    // T03: Adversarial broken unfiltered harmonic Kirchhoff balance rejected
    {
        HarmonicSolution bad = hsol;
        bad.V_h_unfiltered[1][7] *= 1.0001;
        const auto r = oracle_v9::verify_harmonic_thd(hprob, bad);
        check(!r.all_ok && !r.unfiltered_kirchhoff_ok,
              "T03: Adversarial broken unfiltered harmonic Kirchhoff balance rejected");
    }

    // T04: Adversarial spoofed max THD summary rejected
    {
        HarmonicSolution bad = hsol;
        bad.reported_max_thd_filtered_pct = 0.25;
        const auto r = oracle_v9::verify_harmonic_thd(hprob, bad);
        check(!r.all_ok && !r.thd_match_ok,
              "T04: Adversarial spoofed max THD summary rejected");
    }

    // T05: Adversarial spoofed per-bus THD array rejected
    {
        HarmonicSolution bad = hsol;
        bad.reported_thd_filtered_pct[4] *= 0.5;
        const auto r = oracle_v9::verify_harmonic_thd(hprob, bad);
        check(!r.all_ok && !r.thd_match_ok,
              "T05: Adversarial spoofed per-bus THD value rejected");
    }

    // T06: Adversarial under-sized filter failing IEEE 519 (< 5.0%) rejected
    {
        HarmonicSolution bad = hsol;
        bad.filters = {{4, HarmonicFilterType::SINGLE_TUNED, 0.2, 5.0, 10.0}};
        bad.reported_total_filter_mvar = 0.2;
        solve_harmonic_voltages(hprob, &bad.filters, bad.V_h_filtered);
        bad.reported_max_thd_filtered_pct =
            compute_bus_thds(bad.pf_sol.V, bad.V_h_filtered, bad.reported_thd_filtered_pct);
        const auto r = oracle_v9::verify_harmonic_thd(hprob, bad);
        check(!r.all_ok && r.filtered_kirchhoff_ok && !r.filtered_compliant_ieee519,
              "T06: Adversarial under-sized filter violating IEEE 519 (>= 5.0%) rejected");
    }

    // T07: Adversarial filter MVAr budget violation rejected
    {
        HarmonicProblem tight = hprob;
        tight.max_total_filter_mvar = 5.0;
        const auto r = oracle_v9::verify_harmonic_thd(tight, hsol);
        check(!r.all_ok && !r.filter_specs_ok,
              "T07: Adversarial filter MVAr budget violation rejected");
    }

    // T08: Adversarial NaN harmonic voltage rejected
    {
        HarmonicSolution bad = hsol;
        bad.V_h_filtered[2][10] = std::complex<double>(std::numeric_limits<double>::quiet_NaN(), 0.0);
        const auto r = oracle_v9::verify_harmonic_thd(hprob, bad);
        check(!r.all_ok && !r.valid_finite,
              "T08: Adversarial NaN harmonic voltage rejected");
    }

    // T09: 4-Core OpenMP 64-scenario AI-DC harmonic load-sweep parity
    {
        const auto sw = benchmark_v17_harmonic_sweep(64, 4);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] v17 64-Scenario Sweep: " << sw.serial_ms << " -> " << sw.omp_ms
                  << " ms (" << sw.speedup_x << "x), passed=" << sw.scenarios_oracle_passed
                  << "/" << sw.num_scenarios << ", filtered_thd=" << sw.min_filtered_thd_pct
                  << "%.." << sw.max_filtered_thd_pct << "%, diff=" << std::scientific
                  << sw.max_thd_diff_pct << "%\n";
        check(sw.scenarios_oracle_passed == 64 && sw.max_thd_diff_pct < 1e-12,
              "T09: v17 64-scenario OpenMP harmonic sweep deterministic parity & 64/64 PASS");
    }

    // ------------------------------------------------------------------------
    // Part B: Black-Start Cold-Load Restoration Sequence Oracle (T10..T18)
    // ------------------------------------------------------------------------
    const auto bs14_prob = make_ieee14_blackstart_problem();
    const auto bs14_plan = solve_v18_blackstart_restoration(bs14_prob, 6);
    const auto bs14_rep = oracle_v9::verify_blackstart_restoration(bs14_prob, bs14_plan);

    // T10: Valid IEEE-14 6-step black-start restoration accepted
    {
        std::cout << std::fixed << std::setprecision(4)
                  << "    [info] v18 IEEE-14 Black-Start: " << bs14_rep.steps_passed << "/"
                  << bs14_rep.num_steps << " steps PASS | V=[" << bs14_rep.min_v_pu_across_steps
                  << ", " << bs14_rep.max_v_pu_across_steps << "] p.u. | max_line="
                  << std::setprecision(2) << bs14_rep.max_line_loading_pct << "% | crit="
                  << bs14_rep.final_restored_critical_pct << "% | worst_mis="
                  << std::scientific << bs14_rep.worst_mismatch_pu << " p.u.\n";
        check(bs14_rep.all_ok &&
              bs14_rep.num_steps == 6 &&
              bs14_rep.steps_passed == 6 &&
              bs14_rep.worst_mismatch_pu < 1e-12 &&
              bs14_rep.total_trips == 0 &&
              bs14_rep.full_critical_restored &&
              bs14_rep.full_system_restored,
              "T10: v18 IEEE-14 6-step black-start restoration accepted (< 1e-12 p.u., 0 trips)");
    }

    const auto bs30_prob = make_ieee30_blackstart_problem();
    const auto bs30_plan = solve_v18_blackstart_restoration(bs30_prob, 8);
    const auto bs30_rep = oracle_v9::verify_blackstart_restoration(bs30_prob, bs30_plan);

    // T11: Valid IEEE-30 8-step black-start restoration accepted
    {
        std::cout << std::fixed << std::setprecision(4)
                  << "    [info] v18 IEEE-30 Black-Start: " << bs30_rep.steps_passed << "/"
                  << bs30_rep.num_steps << " steps PASS | V=[" << bs30_rep.min_v_pu_across_steps
                  << ", " << bs30_rep.max_v_pu_across_steps << "] p.u. | max_line="
                  << std::setprecision(2) << bs30_rep.max_line_loading_pct << "% | crit="
                  << bs30_rep.final_restored_critical_pct << "% | worst_mis="
                  << std::scientific << bs30_rep.worst_mismatch_pu << " p.u.\n";
        check(bs30_rep.all_ok &&
              bs30_rep.num_steps == 8 &&
              bs30_rep.steps_passed == 8 &&
              bs30_rep.worst_mismatch_pu < 1e-12 &&
              bs30_rep.total_trips == 0 &&
              bs30_rep.full_critical_restored &&
              bs30_rep.full_system_restored,
              "T11: v18 IEEE-30 8-step black-start restoration accepted (< 1e-12 p.u., 0 trips)");
    }

    // T12: Adversarial disconnected island energization rejected
    {
        BlackStartPlan bad = bs30_plan;
        // Energize far-away bus 29 at step 1 without any connecting path
        bad.steps[0].bus_energized[29] = 1;
        bad.steps[0].pf_sol.V[29] = 1.0;
        const auto r = oracle_v9::verify_blackstart_restoration(bs30_prob, bad);
        check(!r.all_ok && !r.all_steps_connected,
              "T12: Adversarial disconnected island energization rejected");
    }

    // T13: Adversarial cranking-power budget violation rejected
    {
        BlackStartProblem tight = bs30_prob;
        // Make NBS generator 1 require 500 MW cranking power (exceeding BS unit Pmax=260 MW)
        tight.cranking_power_mw[1] = 500.0;
        const auto r = oracle_v9::verify_blackstart_restoration(tight, bs30_plan);
        check(!r.all_ok && !r.all_steps_cranking_ok,
              "T13: Adversarial cranking-power budget violation rejected");
    }

    // T14: Adversarial AC Kirchhoff mismatch at intermediate step rejected
    {
        BlackStartPlan bad = bs30_plan;
        bad.steps[3].pf_sol.V[1] += 1e-4;
        const auto r = oracle_v9::verify_blackstart_restoration(bs30_prob, bad);
        check(!r.all_ok && !r.all_steps_kirchhoff_ok,
              "T14: Adversarial AC Kirchhoff mismatch (+1e-4 p.u. at step 4) rejected");
    }

    // T15: Adversarial voltage bound violation (< 0.90 p.u.) rejected
    {
        BlackStartPlan bad = bs14_plan;
        bad.steps[2].pf_sol.V[1] = 0.85;
        const auto r = oracle_v9::verify_blackstart_restoration(bs14_prob, bad);
        check(!r.all_ok && !r.all_steps_voltage_ok,
              "T15: Adversarial voltage bound violation (0.85 < 0.90 p.u.) rejected");
    }

    // T16: Adversarial non-monotonic trip (de-energizing bus mid-restoration) rejected
    {
        BlackStartPlan bad = bs14_plan;
        // Find a bus energized at step 0 (other than slack bus 0) and trip it at step 1
        int trip_bus = -1;
        for (int b = 1; b < static_cast<int>(bs14_prob.base_grid.buses.size()); ++b) {
            if (bad.steps[0].bus_energized[b]) {
                trip_bus = b;
                break;
            }
        }
        if (trip_bus >= 0) {
            bad.steps[1].bus_energized[trip_bus] = 0;
            bad.steps[1].bus_load_mw[trip_bus] = 0.0;
            bad.steps[1].bus_load_mvar[trip_bus] = 0.0;
        }
        const auto r = oracle_v9::verify_blackstart_restoration(bs14_prob, bad);
        check(!r.all_ok && !r.all_steps_monotonic && r.total_trips > 0,
              "T16: Adversarial mid-restoration bus trip / non-monotonicity rejected");
    }

    // T17: Adversarial incomplete critical-load restoration rejected
    {
        BlackStartPlan bad = bs14_plan;
        bad.steps.pop_back(); // Stop before final 100% step
        const auto r = oracle_v9::verify_blackstart_restoration(bs14_prob, bad);
        check(!r.all_ok && !r.full_system_restored,
              "T17: Adversarial incomplete restoration (< 100% load) rejected");
    }

    // T18: 4-Core OpenMP 32-scenario IEEE-30 black-start restoration sweep parity
    {
        const auto sw = benchmark_v18_blackstart_sweep(32, 4);
        std::cout << std::fixed << std::setprecision(2)
                  << "    [info] v18 32-Scenario Sweep: " << sw.serial_ms << " -> " << sw.omp_ms
                  << " ms (" << sw.speedup_x << "x), passed=" << sw.scenarios_oracle_passed
                  << "/" << sw.num_scenarios << ", diff=" << std::scientific
                  << sw.max_mismatch_diff_pu << " p.u.\n";
        check(sw.scenarios_oracle_passed == 32 && sw.max_mismatch_diff_pu < 1e-12,
              "T18: v18 32-scenario OpenMP black-start sweep deterministic parity & 32/32 PASS");
    }

    std::cout << "=== v9 Oracle Tests: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
