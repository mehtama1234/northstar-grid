// ============================================================================
// NorthStar-Grid v4.0.0 — 10,000-Bus Continental Grid, AC WLS State Estimation
//                         & Cyber-Attack Defense, and OTS Switching Benchmark
// Writes results/grid_v4_results.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../data/grid_10000.hpp"
#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v4_oracle.hpp"
#include "../solvers/v2_rcm_sparse_pf.hpp"
#include "../solvers/v7_wls_state_estimation.hpp"
#include "../solvers/v8_ots_switching.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <omp.h>
#include <string>
#include <vector>

using namespace northstar;
using namespace northstar::solvers;
using Clock = std::chrono::steady_clock;

static double elapsed_ms(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

int main() {
    const int threads = omp_get_max_threads();
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v4.0.0 — 10,000-Bus, WLS Cyber-Defense & OTS Suite\n";
    std::cout << " OpenMP Threads: " << threads << " | Frozen Oracles: v1 (<1e-8) + v4\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. 10,000-Bus Continental Transmission Grid (Synthetic-10000)
    // ------------------------------------------------------------------------
    std::cout << "--- 1. 10,000-Bus Continental AC Power Flow (v2 RCM-Sparse) ---\n";
    const Grid g10k = data::make_synthetic_10000();
    const int n10k = static_cast<int>(g10k.buses.size());
    const int nl10k = static_cast<int>(g10k.branches.size());
    const int ng10k = static_cast<int>(g10k.gens.size());

    NRConfig pf_cfg;
    pf_cfg.tol_pu = 1e-12;

    RCMStats st10k;
    auto t0 = Clock::now();
    PowerFlowSolution sol10k = solve_v2_rcm_sparse_pf(g10k, pf_cfg, nullptr, &st10k, threads);
    auto t1 = Clock::now();
    const double solve_10k_ms = elapsed_ms(t0, t1);

    t0 = Clock::now();
    OracleReport rep10k = oracle::verify(g10k, sol10k);
    t1 = Clock::now();
    const double verify_10k_ms = elapsed_ms(t0, t1);

    const double bw_red_10k = static_cast<double>(st10k.bandwidth_before) / std::max(1, st10k.bandwidth_after);

    if (!rep10k.all_ok || rep10k.max_mismatch_pu >= 1e-11 || solve_10k_ms >= 3000.0) {
        std::cerr << "[ERROR] Synthetic-10000 failed oracle or >3s budget! ok=" << rep10k.all_ok
                  << " mis=" << rep10k.max_mismatch_pu << " ms=" << solve_10k_ms << "\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(2)
              << "[Synthetic-10000] (" << n10k << "B/" << nl10k << "E/" << ng10k << "G)"
              << " | BW: " << st10k.bandwidth_before << "->" << st10k.bandwidth_after
              << " (" << bw_red_10k << "x) | v2_rcm: " << solve_10k_ms << " ms"
              << " | iters=" << sol10k.iterations
              << " | mis=" << std::scientific << rep10k.max_mismatch_pu << std::fixed
              << " | V=[" << std::setprecision(4) << rep10k.min_v_pu << "," << rep10k.max_v_pu << "]"
              << " | Oracle v1: " << (rep10k.all_ok ? "PASS" : "FAIL")
              << " (" << std::setprecision(1) << verify_10k_ms << " ms)\n";

    // ------------------------------------------------------------------------
    // 2. AC WLS State Estimation + Chi-Square & r_N Cyber-Attack Defense
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. AC WLS State Estimation & +25-Sigma Cyber-Attack Defense (v7) ---\n";
    std::vector<WLSBenchmarkResult> wls_rows;
    for (const auto& g : {data::make_ieee30(), data::make_ieee118()}) {
        WLSBenchmarkResult r = run_wls_cyber_attack_benchmark(g, 202604, 25.0);
        if (!r.clean_oracle_ok || !r.defense_oracle_ok || !r.attack_detected ||
            !r.exact_meter_localized || r.cleaned_max_v_err_pu >= 5e-3) {
            std::cerr << "[ERROR] WLS Cyber-Attack Defense FAILED on " << r.grid_name << "\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << r.grid_name << "] States=" << r.states << " Meas=" << r.total_measurements
                  << " (PMUs=" << r.pmu_count << ", red=" << r.redundancy_ratio << "x)"
                  << " | Attack=" << r.spoofed_meter_desc
                  << " | J: " << r.attacked_J_pre << " (>" << r.attacked_chi2_threshold << ")"
                  << " -> " << r.cleaned_J_post << " (<=" << r.cleaned_chi2_threshold << ")"
                  << " | rN: " << r.attacked_max_rN_pre << "->" << r.cleaned_max_rN_post
                  << " | max|dV|=" << std::scientific << std::setprecision(2) << r.cleaned_max_v_err_pu
                  << std::fixed << std::setprecision(2)
                  << " | " << r.runtime_ms << " ms | Oracle v4: "
                  << (r.defense_oracle_ok ? "PASS" : "FAIL") << "\n";
        wls_rows.push_back(std::move(r));
    }

    // ------------------------------------------------------------------------
    // 3. Optimal Transmission Switching (OTS) Co-Optimization (v8)
    // ------------------------------------------------------------------------
    std::cout << "\n--- 3. Optimal Transmission Switching (OTS) Braess-Relief (v8) ---\n";
    std::vector<OTSBenchmarkResult> ots_rows;
    for (const auto& g : {make_ieee14_ots(), make_ieee30_ots()}) {
        OTSBenchmarkResult r = solve_v8_ots_switching(g, 2, threads);
        if (!r.base_oracle_ok || !r.ots_oracle_ok || !r.topology_connected ||
            r.cost_savings_pct < 2.0) {
            std::cerr << "[ERROR] OTS FAILED on " << r.grid_name << "\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << r.grid_name << "] Base OPF: $" << r.base_opf_cost_per_hr
                  << "/hr (maxLoad=" << r.base_max_loading_pct << "%) -> OTS: $"
                  << r.ots_opf_cost_per_hr << "/hr (maxLoad=" << r.ots_max_loading_pct
                  << "%) | Savings: -$" << r.cost_savings_per_hr << "/hr (-"
                  << r.cost_savings_pct << "%) | Open: ";
        for (size_t i = 0; i < r.opened_branch_labels.size(); ++i) {
            std::cout << r.opened_branch_labels[i] << (i + 1 < r.opened_branch_labels.size() ? "," : "");
        }
        std::cout << " | " << r.runtime_ms << " ms | Oracle v1+v4: "
                  << (r.ots_oracle_ok ? "PASS" : "FAIL") << "\n";
        ots_rows.push_back(std::move(r));
    }

    // ------------------------------------------------------------------------
    // Write results/grid_v4_results.json
    // ------------------------------------------------------------------------
    {
        std::ofstream ofs("results/grid_v4_results.json");
        if (!ofs) {
            std::cerr << "[ERROR] Cannot open results/grid_v4_results.json\n";
            return 1;
        }
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v4.0.0\",\n";
        ofs << "  \"measured_on_silicon\": true,\n";
        ofs << "  \"gpu_measured\": false,\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"oracle_tol_pu\": 1e-8,\n";
        ofs << "  \"wls_stationarity_tol\": 1e-6,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

        // 1. 10,000-Bus Continental Grid
        ofs << "  \"continental_10000\": {\n";
        ofs << "    \"grid\": \"" << g10k.name << "\",\n";
        ofs << "    \"buses\": " << n10k << ",\n";
        ofs << "    \"branches\": " << nl10k << ",\n";
        ofs << "    \"generators\": " << ng10k << ",\n";
        ofs << "    \"v2_rcm_sparse_ms\": " << solve_10k_ms << ",\n";
        ofs << "    \"oracle_verify_ms\": " << verify_10k_ms << ",\n";
        ofs << "    \"rcm_bandwidth_before\": " << st10k.bandwidth_before << ",\n";
        ofs << "    \"rcm_bandwidth_after\": " << st10k.bandwidth_after << ",\n";
        ofs << "    \"rcm_bandwidth_reduction_x\": " << bw_red_10k << ",\n";
        ofs << "    \"v2_lu_nnz\": " << st10k.lu_nnz << ",\n";
        ofs << "    \"pf_iterations\": " << sol10k.iterations << ",\n";
        ofs << "    \"v2_max_mismatch_pu\": " << std::scientific << rep10k.max_mismatch_pu << std::fixed << ",\n";
        ofs << "    \"v2_oracle_ok\": " << (rep10k.all_ok ? "true" : "false") << ",\n";
        ofs << "    \"min_v_pu\": " << rep10k.min_v_pu << ",\n";
        ofs << "    \"max_v_pu\": " << rep10k.max_v_pu << ",\n";
        ofs << "    \"max_line_loading_pct\": " << rep10k.max_line_loading_pct << ",\n";
        ofs << "    \"total_load_mw\": " << rep10k.total_load_mw << ",\n";
        ofs << "    \"total_loss_mw\": " << rep10k.total_loss_mw << "\n";
        ofs << "  },\n";

        // 2. WLS State Estimation & Cyber-Attack Defense
        ofs << "  \"wls_state_estimation\": [\n";
        for (size_t i = 0; i < wls_rows.size(); ++i) {
            const auto& r = wls_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << r.grid_name << "\",\n";
            ofs << "      \"buses\": " << r.buses << ",\n";
            ofs << "      \"states\": " << r.states << ",\n";
            ofs << "      \"total_measurements\": " << r.total_measurements << ",\n";
            ofs << "      \"pmu_count\": " << r.pmu_count << ",\n";
            ofs << "      \"redundancy_ratio\": " << r.redundancy_ratio << ",\n";
            ofs << "      \"clean_J\": " << r.clean_J << ",\n";
            ofs << "      \"clean_chi2_threshold\": " << r.clean_chi2_threshold << ",\n";
            ofs << "      \"clean_grad_inf\": " << std::scientific << r.clean_grad_inf << std::fixed << ",\n";
            ofs << "      \"clean_max_v_err_pu\": " << std::scientific << r.clean_max_v_err_pu << std::fixed << ",\n";
            ofs << "      \"clean_max_theta_err_rad\": " << std::scientific << r.clean_max_theta_err_rad << std::fixed << ",\n";
            ofs << "      \"clean_oracle_ok\": " << (r.clean_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"spoofed_meter_idx\": " << r.spoofed_meter_idx << ",\n";
            ofs << "      \"spoofed_meter_desc\": \"" << r.spoofed_meter_desc << "\",\n";
            ofs << "      \"attack_sigma\": " << r.attack_sigma << ",\n";
            ofs << "      \"attacked_J_pre\": " << r.attacked_J_pre << ",\n";
            ofs << "      \"attacked_chi2_threshold\": " << r.attacked_chi2_threshold << ",\n";
            ofs << "      \"attacked_max_rN_pre\": " << r.attacked_max_rN_pre << ",\n";
            ofs << "      \"cleaned_J_post\": " << r.cleaned_J_post << ",\n";
            ofs << "      \"cleaned_chi2_threshold\": " << r.cleaned_chi2_threshold << ",\n";
            ofs << "      \"cleaned_max_rN_post\": " << r.cleaned_max_rN_post << ",\n";
            ofs << "      \"cleaned_grad_inf\": " << std::scientific << r.cleaned_grad_inf << std::fixed << ",\n";
            ofs << "      \"cleaned_max_v_err_pu\": " << std::scientific << r.cleaned_max_v_err_pu << std::fixed << ",\n";
            ofs << "      \"cleaned_max_theta_err_rad\": " << std::scientific << r.cleaned_max_theta_err_rad << std::fixed << ",\n";
            ofs << "      \"attack_detected\": " << (r.attack_detected ? "true" : "false") << ",\n";
            ofs << "      \"exact_meter_localized\": " << (r.exact_meter_localized ? "true" : "false") << ",\n";
            ofs << "      \"defense_oracle_ok\": " << (r.defense_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"runtime_ms\": " << r.runtime_ms << "\n";
            ofs << "    }" << (i + 1 < wls_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        // 3. Optimal Transmission Switching (OTS)
        ofs << "  \"ots_switching\": [\n";
        for (size_t i = 0; i < ots_rows.size(); ++i) {
            const auto& r = ots_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << r.grid_name << "\",\n";
            ofs << "      \"buses\": " << r.buses << ",\n";
            ofs << "      \"branches\": " << r.branches << ",\n";
            ofs << "      \"generators\": " << r.gens << ",\n";
            ofs << "      \"candidates_evaluated\": " << r.candidates_evaluated << ",\n";
            ofs << "      \"opened_branches\": [";
            for (size_t k = 0; k < r.opened_branches.size(); ++k) {
                ofs << r.opened_branches[k] << (k + 1 < r.opened_branches.size() ? ", " : "");
            }
            ofs << "],\n";
            ofs << "      \"opened_branch_labels\": [";
            for (size_t k = 0; k < r.opened_branch_labels.size(); ++k) {
                ofs << "\"" << r.opened_branch_labels[k] << "\""
                    << (k + 1 < r.opened_branch_labels.size() ? ", " : "");
            }
            ofs << "],\n";
            ofs << "      \"base_opf_cost_per_hr\": " << r.base_opf_cost_per_hr << ",\n";
            ofs << "      \"ots_opf_cost_per_hr\": " << r.ots_opf_cost_per_hr << ",\n";
            ofs << "      \"cost_savings_per_hr\": " << r.cost_savings_per_hr << ",\n";
            ofs << "      \"cost_savings_pct\": " << r.cost_savings_pct << ",\n";
            ofs << "      \"base_max_loading_pct\": " << r.base_max_loading_pct << ",\n";
            ofs << "      \"ots_max_loading_pct\": " << r.ots_max_loading_pct << ",\n";
            ofs << "      \"ots_max_mismatch_pu\": " << std::scientific << r.ots_max_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"topology_connected\": " << (r.topology_connected ? "true" : "false") << ",\n";
            ofs << "      \"base_oracle_ok\": " << (r.base_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"ots_oracle_ok\": " << (r.ots_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"runtime_ms\": " << r.runtime_ms << "\n";
            ofs << "    }" << (i + 1 < ots_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ]\n";
        ofs << "}\n";
    }

    if (!global_ok) {
        std::cerr << "[FAIL] One or more v4.0.0 oracle verification gates failed!\n";
        return 1;
    }
    std::cout << "\nALL NORTHSTAR-GRID v4.0.0 BENCHMARK & FROZEN ORACLE GATES PASSED.\n";
    return 0;
}
