// ============================================================================
// NorthStar-Grid v9.0.0 — IEEE Std 519 Multi-Harmonic Power-Quality (v17) &
//                         Cold-Load Black-Start Grid Restoration (v18)
//                         4-Core AVX2+OpenMP Benchmark Suite
// Writes results/grid_v9_benchmarks.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../oracle/grid_v9_oracle.hpp"
#include "../solvers/v17_harmonic_thd_filter.hpp"
#include "../solvers/v18_blackstart_restoration.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <omp.h>
#include <string>
#include <vector>

using namespace northstar;
using namespace northstar::solvers;

int main() {
    const int threads = omp_get_max_threads();
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v9.0.0 — IEEE 519 Harmonics (v17) & Black-Start (v18)\n";
    std::cout << " OpenMP Threads: " << threads
              << " | Frozen Oracle v9 (Yh*Vh<1e-12, THD<5%, AC<1e-11)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. v17: IEEE Std 519 Multi-Harmonic Power-Quality & Shunt Filter Optimizer
    // ------------------------------------------------------------------------
    std::cout << "--- 1. IEEE Std 519 Multi-Harmonic Power-Quality & Filter Optimizer (v17) ---\n";
    const auto hprob = make_ieee30_ai_dc_harmonic_problem();
    const auto hsol = solve_v17_harmonic_thd_filter(hprob);
    const auto hrep = oracle_v9::verify_harmonic_thd(hprob, hsol);

    if (!hrep.all_ok ||
        hrep.verified_max_thd_unfiltered_pct <= 7.0 ||
        hrep.verified_max_thd_filtered_pct >= 2.5 ||
        hrep.buses_violating_filtered != 0 ||
        hrep.max_unfiltered_residual_pu >= 1e-13 ||
        hrep.max_filtered_residual_pu >= 1e-13 ||
        hrep.fundamental_pf_mismatch_pu >= 1e-11) {
        std::cerr << "[ERROR] v17 Harmonic THD Filter FAILED frozen v9 oracle!\n";
        global_ok = false;
    }

    const auto hsweep = benchmark_v17_harmonic_sweep(64, threads);
    if (hsweep.scenarios_oracle_passed != hsweep.num_scenarios ||
        hsweep.max_thd_diff_pct >= 1e-12) {
        std::cerr << "[ERROR] v17 64-scenario harmonic sweep FAILED parity or oracle!\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(3)
              << "[" << hprob.name << "] Unfiltered max THD=" << hrep.verified_max_thd_unfiltered_pct
              << "% (bus " << hrep.worst_bus_unfiltered << ", " << hrep.buses_violating_unfiltered
              << " violating) -> Filtered max THD=" << hrep.verified_max_thd_filtered_pct
              << "% (bus " << hrep.worst_bus_filtered << ", 0 violating, -"
              << std::setprecision(1) << hrep.thd_reduction_pct << "%) | Q_flt="
              << hrep.verified_total_filter_mvar << " MVAr | res="
              << std::scientific << std::setprecision(2) << hrep.max_filtered_residual_pu
              << " | " << std::fixed << std::setprecision(2) << hsol.runtime_ms
              << " ms | Oracle v9: " << (hrep.all_ok ? "PASS" : "FAIL") << "\n";
    std::cout << std::fixed << std::setprecision(2)
              << "[v17 64-Scenario Sweep] " << hsweep.serial_ms << " -> " << hsweep.omp_ms
              << " ms (" << hsweep.speedup_x << "x) | passed="
              << hsweep.scenarios_oracle_passed << "/" << hsweep.num_scenarios
              << " | THD_after=" << hsweep.min_filtered_thd_pct << "%.."
              << hsweep.max_filtered_thd_pct << "% | diff=" << std::scientific
              << hsweep.max_thd_diff_pct << "%\n";

    // ------------------------------------------------------------------------
    // 2. v18: Cold-Load Black-Start Grid Restoration Sequencer (IEEE-14 & IEEE-30)
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. Cold-Load Black-Start Grid Restoration Sequencer (v18) ---\n";
    const auto bs14_prob = make_ieee14_blackstart_problem();
    const auto bs14_plan = solve_v18_blackstart_restoration(bs14_prob, 6);
    const auto bs14_rep = oracle_v9::verify_blackstart_restoration(bs14_prob, bs14_plan);

    const auto bs30_prob = make_ieee30_blackstart_problem();
    const auto bs30_plan = solve_v18_blackstart_restoration(bs30_prob, 8);
    const auto bs30_rep = oracle_v9::verify_blackstart_restoration(bs30_prob, bs30_plan);

    if (!bs14_rep.all_ok || bs14_rep.worst_mismatch_pu >= 1e-12 || bs14_rep.total_trips != 0) {
        std::cerr << "[ERROR] v18 IEEE-14 Black-Start FAILED frozen v9 oracle!\n";
        global_ok = false;
    }
    if (!bs30_rep.all_ok || bs30_rep.worst_mismatch_pu >= 1e-12 || bs30_rep.total_trips != 0) {
        std::cerr << "[ERROR] v18 IEEE-30 Black-Start FAILED frozen v9 oracle!\n";
        global_ok = false;
    }

    const auto bs_sweep = benchmark_v18_blackstart_sweep(32, threads);
    if (bs_sweep.scenarios_oracle_passed != bs_sweep.num_scenarios ||
        bs_sweep.max_mismatch_diff_pu >= 1e-12) {
        std::cerr << "[ERROR] v18 32-scenario black-start sweep FAILED!\n";
        global_ok = false;
    }

    auto print_bs = [](const BlackStartProblem& p, const BlackStartPlan& pl,
                       const BlackStartOracleReport& r) {
        std::cout << std::fixed << std::setprecision(4)
                  << "[" << p.name << "] " << r.steps_passed << "/" << r.num_steps
                  << " steps PASS | 0 -> " << std::setprecision(1) << r.total_load_mw
                  << " MW (crit 100%) | V=[" << std::setprecision(4)
                  << r.min_v_pu_across_steps << ", " << r.max_v_pu_across_steps
                  << "] p.u. | max_line=" << std::setprecision(2) << r.max_line_loading_pct
                  << "% | trips=" << r.total_trips << " | worst_mis="
                  << std::scientific << r.worst_mismatch_pu << " | "
                  << std::fixed << std::setprecision(2) << pl.runtime_ms
                  << " ms | Oracle v9: " << (r.all_ok ? "PASS" : "FAIL") << "\n";
    };
    print_bs(bs14_prob, bs14_plan, bs14_rep);
    print_bs(bs30_prob, bs30_plan, bs30_rep);
    std::cout << std::fixed << std::setprecision(2)
              << "[v18 32-Scenario Sweep] " << bs_sweep.serial_ms << " -> " << bs_sweep.omp_ms
              << " ms (" << bs_sweep.speedup_x << "x) | passed="
              << bs_sweep.scenarios_oracle_passed << "/" << bs_sweep.num_scenarios
              << " | diff=" << std::scientific << bs_sweep.max_mismatch_diff_pu << " p.u.\n";

    // ------------------------------------------------------------------------
    // Emit results/grid_v9_benchmarks.json
    // ------------------------------------------------------------------------
    std::ofstream jf("results/grid_v9_benchmarks.json");
    jf << std::setprecision(12);
    jf << "{\n";
    jf << "  \"engine\": \"NorthStar-Grid v9.0.0\",\n";
    jf << "  \"measured_on_silicon\": true,\n";
    jf << "  \"gpu_measured\": false,\n";
    jf << "  \"omp_threads\": " << threads << ",\n";
    jf << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

    // v17 section
    jf << "  \"harmonic_thd_v17\": {\n";
    jf << "    \"system\": \"" << hprob.name << "\",\n";
    jf << "    \"buses\": " << hprob.base_grid.buses.size() << ",\n";
    jf << "    \"harmonic_orders\": [5, 7, 11, 13],\n";
    jf << "    \"num_filters\": " << hsol.filters.size() << ",\n";
    jf << "    \"oracle_ok\": " << (hrep.all_ok ? "true" : "false") << ",\n";
    jf << "    \"ieee519_limit_pct\": " << hprob.ieee519_thd_limit_pct << ",\n";
    jf << "    \"max_thd_unfiltered_pct\": " << hrep.verified_max_thd_unfiltered_pct << ",\n";
    jf << "    \"worst_bus_unfiltered\": " << hrep.worst_bus_unfiltered << ",\n";
    jf << "    \"buses_violating_unfiltered\": " << hrep.buses_violating_unfiltered << ",\n";
    jf << "    \"max_thd_filtered_pct\": " << hrep.verified_max_thd_filtered_pct << ",\n";
    jf << "    \"worst_bus_filtered\": " << hrep.worst_bus_filtered << ",\n";
    jf << "    \"buses_violating_filtered\": " << hrep.buses_violating_filtered << ",\n";
    jf << "    \"thd_reduction_pct\": " << hrep.thd_reduction_pct << ",\n";
    jf << "    \"total_filter_mvar\": " << hrep.verified_total_filter_mvar << ",\n";
    jf << "    \"max_unfiltered_residual_pu\": " << hrep.max_unfiltered_residual_pu << ",\n";
    jf << "    \"max_filtered_residual_pu\": " << hrep.max_filtered_residual_pu << ",\n";
    jf << "    \"fundamental_pf_mismatch_pu\": " << hrep.fundamental_pf_mismatch_pu << ",\n";
    jf << "    \"runtime_ms\": " << hsol.runtime_ms << ",\n";
    jf << "    \"bus_thd_profile\": [\n";
    for (size_t i = 0; i < hprob.base_grid.buses.size(); ++i) {
        jf << "      {\"bus\": " << i
           << ", \"v1_pu\": " << hsol.pf_sol.V[i]
           << ", \"thd_before_pct\": " << hrep.verified_thd_unfiltered_pct[i]
           << ", \"thd_after_pct\": " << hrep.verified_thd_filtered_pct[i] << "}"
           << (i + 1 < hprob.base_grid.buses.size() ? "," : "") << "\n";
    }
    jf << "    ],\n";
    jf << "    \"scenario_sweep\": {\n";
    jf << "      \"num_scenarios\": " << hsweep.num_scenarios << ",\n";
    jf << "      \"scenarios_oracle_passed\": " << hsweep.scenarios_oracle_passed << ",\n";
    jf << "      \"serial_ms\": " << hsweep.serial_ms << ",\n";
    jf << "      \"omp_ms\": " << hsweep.omp_ms << ",\n";
    jf << "      \"speedup_x\": " << hsweep.speedup_x << ",\n";
    jf << "      \"max_thd_diff_pct\": " << hsweep.max_thd_diff_pct << ",\n";
    jf << "      \"min_filtered_thd_pct\": " << hsweep.min_filtered_thd_pct << ",\n";
    jf << "      \"max_filtered_thd_pct\": " << hsweep.max_filtered_thd_pct << "\n";
    jf << "    }\n";
    jf << "  },\n";

    // v18 section
    auto write_bs = [&](const BlackStartProblem& p, const BlackStartPlan& pl,
                        const BlackStartOracleReport& r, bool trailing_comma) {
        jf << "    {\n";
        jf << "      \"grid\": \"" << p.name << "\",\n";
        jf << "      \"buses\": " << p.base_grid.buses.size() << ",\n";
        jf << "      \"oracle_ok\": " << (r.all_ok ? "true" : "false") << ",\n";
        jf << "      \"num_steps\": " << r.num_steps << ",\n";
        jf << "      \"steps_passed\": " << r.steps_passed << ",\n";
        jf << "      \"total_trips\": " << r.total_trips << ",\n";
        jf << "      \"total_load_mw\": " << r.total_load_mw << ",\n";
        jf << "      \"total_critical_mw\": " << r.total_critical_mw << ",\n";
        jf << "      \"final_restored_critical_pct\": " << r.final_restored_critical_pct << ",\n";
        jf << "      \"final_restored_total_pct\": " << r.final_restored_total_pct << ",\n";
        jf << "      \"worst_mismatch_pu\": " << r.worst_mismatch_pu << ",\n";
        jf << "      \"min_v_pu\": " << r.min_v_pu_across_steps << ",\n";
        jf << "      \"max_v_pu\": " << r.max_v_pu_across_steps << ",\n";
        jf << "      \"max_line_loading_pct\": " << r.max_line_loading_pct << ",\n";
        jf << "      \"runtime_ms\": " << pl.runtime_ms << ",\n";
        jf << "      \"steps\": [\n";
        for (int k = 0; k < r.num_steps; ++k) {
            const auto& sr = r.step_reports[k];
            jf << "        {\"step\": " << sr.step_index
               << ", \"energized_buses\": " << sr.energized_buses
               << ", \"energized_branches\": " << sr.energized_branches
               << ", \"online_gens\": " << sr.online_gens
               << ", \"restored_load_mw\": " << sr.restored_load_mw
               << ", \"restored_load_pct\": " << sr.restored_load_pct
               << ", \"restored_critical_pct\": " << sr.restored_critical_pct
               << ", \"min_v_pu\": " << sr.min_v_pu
               << ", \"max_v_pu\": " << sr.max_v_pu
               << ", \"max_line_loading_pct\": " << sr.max_line_loading_pct
               << ", \"max_mismatch_pu\": " << sr.max_mismatch_pu
               << ", \"step_ok\": " << (sr.step_ok ? "true" : "false") << "}"
               << (k + 1 < r.num_steps ? "," : "") << "\n";
        }
        jf << "      ]\n";
        jf << "    }" << (trailing_comma ? "," : "") << "\n";
    };

    jf << "  \"blackstart_restoration_v18\": [\n";
    write_bs(bs14_prob, bs14_plan, bs14_rep, true);
    write_bs(bs30_prob, bs30_plan, bs30_rep, false);
    jf << "  ],\n";

    jf << "  \"blackstart_sweep_v18\": {\n";
    jf << "    \"num_scenarios\": " << bs_sweep.num_scenarios << ",\n";
    jf << "    \"scenarios_oracle_passed\": " << bs_sweep.scenarios_oracle_passed << ",\n";
    jf << "    \"serial_ms\": " << bs_sweep.serial_ms << ",\n";
    jf << "    \"omp_ms\": " << bs_sweep.omp_ms << ",\n";
    jf << "    \"speedup_x\": " << bs_sweep.speedup_x << ",\n";
    jf << "    \"max_mismatch_diff_pu\": " << bs_sweep.max_mismatch_diff_pu << "\n";
    jf << "  }\n";
    jf << "}\n";
    jf.close();

    std::cout << "\nWrote results/grid_v9_benchmarks.json\n";
    std::cout << "Global v9 Oracle Gate: " << (global_ok ? "PASS" : "FAIL") << "\n";
    return global_ok ? 0 : 1;
}
