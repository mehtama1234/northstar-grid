// ============================================================================
// NorthStar-Grid v6.0.0 — Hybrid AC / Multi-Terminal VSC-HVDC &
//                         Three-Phase Unbalanced Distribution Benchmark Suite
// Writes results/grid_v6_results.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v6_oracle.hpp"
#include "../solvers/v11_hvdc_ac_hybrid.hpp"
#include "../solvers/v12_three_phase_dist.hpp"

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
    std::cout << " NorthStar-Grid v6.0.0 — Hybrid VSC-HVDC & 3-Phase Distribution\n";
    std::cout << " OpenMP Threads: " << threads << " | Frozen Oracle v6 (AC<1e-10, DC/VSC<1e-11, 3ph<1e-10)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. Hybrid AC / 4-Terminal +/-500 kV VSC-HVDC Power Flow (v11)
    // ------------------------------------------------------------------------
    std::cout << "--- 1. Hybrid AC / 4-Terminal +/-500 kV VSC-HVDC Power Flow (v11) ---\n";
    const HVDCHybridSystem hvdc_sys = make_ieee30_hvdc_4term();
    const HVDCHybridSolution hvdc_sol = solve_v11_hvdc_ac_hybrid(hvdc_sys);
    const HVDCOracleReport hvdc_rep = oracle_v6::verify_hvdc_hybrid(hvdc_sys, hvdc_sol);

    if (!hvdc_sol.converged || !hvdc_rep.all_ok ||
        hvdc_rep.max_ac_mismatch_pu >= 1e-12 ||
        hvdc_rep.max_dc_mismatch_pu >= 1e-12 ||
        hvdc_rep.max_conv_balance_err_pu >= 1e-12) {
        std::cerr << "[ERROR] v11 HVDC Hybrid FAILED frozen v6 oracle!\n";
        global_ok = false;
    }

    const double base_mva = hvdc_sys.ac_grid.base_mva;
    const double wind_mw = std::abs(hvdc_sol.P_ac_conv_pu[0]) * base_mva;
    const double ai_dc_mw = hvdc_sol.P_ac_conv_pu[1] * base_mva;

    std::cout << std::fixed << std::setprecision(2)
              << "[" << hvdc_sys.name << "] "
              << "Offshore Wind=" << wind_mw << " MW -> AI-DC=" << ai_dc_mw << " MW"
              << " | DC Loss=" << hvdc_rep.total_dc_loss_mw << " MW"
              << " | VSC Loss=" << hvdc_rep.total_conv_loss_mw << " MW"
              << " | V_dc=[" << std::setprecision(4) << hvdc_rep.min_v_dc_pu << ", " << hvdc_rep.max_v_dc_pu << "]"
              << " | Max VSC Load=" << std::setprecision(1) << hvdc_rep.max_conv_loading_pct << "%\n"
              << "  AC mis=" << std::scientific << std::setprecision(2) << hvdc_rep.max_ac_mismatch_pu
              << " | DC mis=" << hvdc_rep.max_dc_mismatch_pu
              << " | VSC bal=" << hvdc_rep.max_conv_balance_err_pu
              << std::fixed << std::setprecision(3)
              << " | iters=" << hvdc_sol.iterations
              << " | " << hvdc_sol.runtime_ms << " ms | Oracle v6: "
              << (hvdc_rep.all_ok ? "PASS" : "FAIL") << "\n";

    // ------------------------------------------------------------------------
    // 2. Three-Phase Unbalanced Distribution BFS & Phase Rebalancing (v12)
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. Three-Phase Unbalanced Distribution & Phase Rebalancing (v12) ---\n";
    std::vector<ThreePhaseRebalanceResult> dist_rows;
    for (const auto& feeder : {make_ieee37_unbalanced_feeder(), make_ieee123_unbalanced_feeder()}) {
        ThreePhaseRebalanceResult r = optimize_v12_phase_rebalancing(feeder);
        if (!r.before_report.all_ok || !r.after_report.all_ok ||
            r.after_report.max_mismatch_pu >= 1e-12 ||
            r.vuf_before_pct <= 2.5 || r.vuf_after_pct >= 1.0 ||
            !r.after_report.vuf_iec_ok || r.loss_after_kw >= r.loss_before_kw) {
            std::cerr << "[ERROR] v12 3-Phase Rebalancing FAILED gate on " << feeder.name << "!\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(3)
                  << "[" << r.feeder_name << "] " << r.num_nodes << "N/" << r.num_lines << "L"
                  << " | VUF: " << r.vuf_before_pct << "% -> " << r.vuf_after_pct
                  << "% (-" << std::setprecision(1) << r.vuf_reduction_pct << "%)"
                  << " | Loss: " << std::setprecision(2) << r.loss_before_kw << " -> "
                  << r.loss_after_kw << " kW (-" << std::setprecision(1) << r.loss_reduction_pct << "%)"
                  << " | Vmin: " << std::setprecision(4) << r.min_v_before_pu << " -> " << r.min_v_after_pu
                  << " | Rephased: " << r.nodes_rephased << "/" << (r.num_nodes - 1)
                  << " | mis=" << std::scientific << std::setprecision(2) << r.after_report.max_mismatch_pu
                  << std::fixed << std::setprecision(2)
                  << " | " << r.runtime_ms << " ms | Oracle v6: "
                  << (r.after_report.all_ok ? "PASS" : "FAIL") << "\n";
        dist_rows.push_back(std::move(r));
    }

    // ------------------------------------------------------------------------
    // Write results/grid_v6_results.json
    // ------------------------------------------------------------------------
    {
        std::ofstream ofs("results/grid_v6_results.json");
        if (!ofs) {
            std::cerr << "[ERROR] Cannot open results/grid_v6_results.json\n";
            return 1;
        }
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v6.0.0\",\n";
        ofs << "  \"measured_on_silicon\": true,\n";
        ofs << "  \"gpu_measured\": false,\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"hvdc_ac_tol_pu\": 1e-10,\n";
        ofs << "  \"hvdc_dc_tol_pu\": 1e-11,\n";
        ofs << "  \"three_phase_tol_pu\": 1e-10,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

        // 1. Hybrid AC / VSC-HVDC section
        ofs << "  \"hvdc_ac_hybrid\": {\n";
        ofs << "    \"system\": \"" << hvdc_sys.name << "\",\n";
        ofs << "    \"dc_kv_nominal\": " << hvdc_sys.dc_kv_nominal << ",\n";
        ofs << "    \"ac_buses\": " << hvdc_sys.ac_grid.buses.size() << ",\n";
        ofs << "    \"ac_branches\": " << hvdc_sys.ac_grid.branches.size() << ",\n";
        ofs << "    \"dc_buses\": " << hvdc_sys.dc_buses.size() << ",\n";
        ofs << "    \"dc_cables\": " << hvdc_sys.dc_branches.size() << ",\n";
        ofs << "    \"converters\": " << hvdc_sys.converters.size() << ",\n";
        ofs << "    \"converged\": " << (hvdc_sol.converged ? "true" : "false") << ",\n";
        ofs << "    \"iterations\": " << hvdc_sol.iterations << ",\n";
        ofs << "    \"oracle_ok\": " << (hvdc_rep.all_ok ? "true" : "false") << ",\n";
        ofs << "    \"max_ac_mismatch_pu\": " << std::scientific << hvdc_rep.max_ac_mismatch_pu << std::fixed << ",\n";
        ofs << "    \"max_dc_mismatch_pu\": " << std::scientific << hvdc_rep.max_dc_mismatch_pu << std::fixed << ",\n";
        ofs << "    \"max_conv_balance_err_pu\": " << std::scientific << hvdc_rep.max_conv_balance_err_pu << std::fixed << ",\n";
        ofs << "    \"max_conv_loss_model_err_pu\": " << std::scientific << hvdc_rep.max_conv_loss_model_err_pu << std::fixed << ",\n";
        ofs << "    \"min_v_dc_pu\": " << hvdc_rep.min_v_dc_pu << ",\n";
        ofs << "    \"max_v_dc_pu\": " << hvdc_rep.max_v_dc_pu << ",\n";
        ofs << "    \"min_v_ac_pu\": " << hvdc_rep.min_v_ac_pu << ",\n";
        ofs << "    \"max_v_ac_pu\": " << hvdc_rep.max_v_ac_pu << ",\n";
        ofs << "    \"max_conv_loading_pct\": " << hvdc_rep.max_conv_loading_pct << ",\n";
        ofs << "    \"total_dc_loss_mw\": " << hvdc_rep.total_dc_loss_mw << ",\n";
        ofs << "    \"total_conv_loss_mw\": " << hvdc_rep.total_conv_loss_mw << ",\n";
        ofs << "    \"total_ac_loss_mw\": " << hvdc_rep.total_ac_loss_mw << ",\n";
        ofs << "    \"wind_delivered_mw\": " << wind_mw << ",\n";
        ofs << "    \"ai_dc_delivered_mw\": " << ai_dc_mw << ",\n";
        ofs << "    \"runtime_ms\": " << hvdc_sol.runtime_ms << ",\n";
        ofs << "    \"terminals\": [\n";
        for (size_t c = 0; c < hvdc_sys.converters.size(); ++c) {
            const auto& cv = hvdc_sys.converters[c];
            const double pac_mw = hvdc_sol.P_ac_conv_pu[c] * base_mva;
            const double qac_mvar = hvdc_sol.Q_ac_conv_pu[c] * base_mva;
            const double pdc_mw = hvdc_sol.P_dc_conv_pu[c] * base_mva;
            const double ploss_mw = hvdc_sol.P_loss_conv_pu[c] * base_mva;
            const double s_mva = std::hypot(pac_mw, qac_mvar);
            const double load_pct = 100.0 * s_mva / cv.s_max_mva;
            ofs << "      {\n";
            ofs << "        \"id\": " << cv.id << ",\n";
            ofs << "        \"name\": \"" << cv.name << "\",\n";
            ofs << "        \"ac_bus\": " << cv.ac_bus << ",\n";
            ofs << "        \"dc_bus\": " << cv.dc_bus << ",\n";
            ofs << "        \"v_ac_pu\": " << hvdc_sol.ac_sol.V[cv.ac_bus] << ",\n";
            ofs << "        \"v_dc_pu\": " << hvdc_sol.V_dc[cv.dc_bus] << ",\n";
            ofs << "        \"p_ac_mw\": " << pac_mw << ",\n";
            ofs << "        \"q_ac_mvar\": " << qac_mvar << ",\n";
            ofs << "        \"p_dc_mw\": " << pdc_mw << ",\n";
            ofs << "        \"p_loss_mw\": " << ploss_mw << ",\n";
            ofs << "        \"s_mva\": " << s_mva << ",\n";
            ofs << "        \"s_max_mva\": " << cv.s_max_mva << ",\n";
            ofs << "        \"loading_pct\": " << load_pct << "\n";
            ofs << "      }" << (c + 1 < hvdc_sys.converters.size() ? "," : "") << "\n";
        }
        ofs << "    ]\n";
        ofs << "  },\n";

        // 2. Three-Phase Unbalanced Distribution Rebalancing section
        ofs << "  \"three_phase_distribution\": [\n";
        for (size_t i = 0; i < dist_rows.size(); ++i) {
            const auto& r = dist_rows[i];
            ofs << "    {\n";
            ofs << "      \"feeder\": \"" << r.feeder_name << "\",\n";
            ofs << "      \"nodes\": " << r.num_nodes << ",\n";
            ofs << "      \"lines\": " << r.num_lines << ",\n";
            ofs << "      \"nodes_rephased\": " << r.nodes_rephased << ",\n";
            ofs << "      \"total_load_kw\": " << r.after_report.total_load_kw_calc << ",\n";
            ofs << "      \"vuf_before_pct\": " << r.vuf_before_pct << ",\n";
            ofs << "      \"vuf_after_pct\": " << r.vuf_after_pct << ",\n";
            ofs << "      \"vuf_reduction_pct\": " << r.vuf_reduction_pct << ",\n";
            ofs << "      \"iec_vuf_limit_pct\": 2.0,\n";
            ofs << "      \"vuf_iec_ok_after\": " << (r.after_report.vuf_iec_ok ? "true" : "false") << ",\n";
            ofs << "      \"loss_before_kw\": " << r.loss_before_kw << ",\n";
            ofs << "      \"loss_after_kw\": " << r.loss_after_kw << ",\n";
            ofs << "      \"loss_reduction_kw\": " << r.loss_reduction_kw << ",\n";
            ofs << "      \"loss_reduction_pct\": " << r.loss_reduction_pct << ",\n";
            ofs << "      \"min_v_before_pu\": " << r.min_v_before_pu << ",\n";
            ofs << "      \"max_v_before_pu\": " << r.before_report.max_v_pu << ",\n";
            ofs << "      \"min_v_after_pu\": " << r.min_v_after_pu << ",\n";
            ofs << "      \"max_v_after_pu\": " << r.after_report.max_v_pu << ",\n";
            ofs << "      \"before_max_mismatch_pu\": " << std::scientific << r.before_report.max_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"after_max_mismatch_pu\": " << std::scientific << r.after_report.max_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"before_oracle_ok\": " << (r.before_report.all_ok ? "true" : "false") << ",\n";
            ofs << "      \"after_oracle_ok\": " << (r.after_report.all_ok ? "true" : "false") << ",\n";
            ofs << "      \"runtime_ms\": " << r.runtime_ms << "\n";
            ofs << "    }" << (i + 1 < dist_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ]\n";
        ofs << "}\n";
    }

    if (!global_ok) {
        std::cerr << "[FAIL] One or more v6.0.0 oracle verification gates failed!\n";
        return 1;
    }
    std::cout << "\nALL NORTHSTAR-GRID v6.0.0 BENCHMARK & FROZEN ORACLE GATES PASSED.\n";
    return 0;
}
