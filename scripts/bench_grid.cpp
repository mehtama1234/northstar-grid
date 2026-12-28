// ============================================================================
// NorthStar-Grid v1.0.0 — 4-Core Hardware Benchmark & Oracle Verification Suite
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../solvers/v0_dense_nr.hpp"
#include "../solvers/v1_sparse_nr.hpp"
#include "../solvers/v2_avx2_n1_screener.hpp"
#include "../solvers/v3_ac_opf_microgrid.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <omp.h>
#include <sstream>
#include <string>
#include <vector>

using namespace northstar;
using namespace northstar::solvers;

using Clock = std::chrono::steady_clock;

struct PFBenchRow {
    std::string grid_name;
    int buses = 0;
    int branches = 0;
    int gens = 0;

    double v0_us = 0.0;
    int v0_iters = 0;
    double v0_mismatch = 0.0;
    bool v0_oracle_ok = false;

    double v1_us = 0.0;
    int v1_iters = 0;
    double v1_mismatch = 0.0;
    bool v1_oracle_ok = false;
    double sparse_speedup = 0.0;

    double min_v_pu = 0.0;
    double max_v_pu = 0.0;
    double max_line_loading_pct = 0.0;
    double total_load_mw = 0.0;
    double total_loss_mw = 0.0;

    // N-1 screening
    int n1_screened = 0;
    int n1_bridges = 0;
    int n1_critical = 0;
    int n1_oracle_kirchhoff_ok = 0;
    double n1_worst_loading_pct = 0.0;
    double n1_lowest_v_pu = 0.0;
    double n1_1t_ms = 0.0;
    double n1_4t_ms = 0.0;
    double n1_4t_speedup = 0.0;
    double n1_cont_per_sec = 0.0;

    // AC-OPF
    double opf_base_cost = 0.0;
    double opf_opt_cost = 0.0;
    double opf_savings_pct = 0.0;
    double opf_ms = 0.0;
    double opf_mismatch = 0.0;
    bool opf_oracle_ok = false;
};

static double elapsed_us(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
}

int main() {
    const int threads = omp_get_max_threads();
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v1.0.0 — Hardware-Verified AC Power Flow & OPF Suite\n";
    std::cout << " OpenMP Threads: " << threads << " | Oracle: Frozen FP64 Kirchhoff (< 1e-8)\n";
    std::cout << "====================================================================\n\n";

    std::vector<Grid> grids = {
        data::make_ieee14(),
        data::make_ieee30(),
        data::make_ieee57(),
        data::make_ieee118()
    };

    std::vector<PFBenchRow> rows;
    bool global_ok = true;

    for (const auto& g : grids) {
        PFBenchRow row;
        row.grid_name = g.name;
        row.buses = static_cast<int>(g.buses.size());
        row.branches = static_cast<int>(g.branches.size());
        row.gens = static_cast<int>(g.gens.size());

        // Adaptive repeat count so timing is clean & accurate
        const int pf_reps = (row.buses <= 30) ? 200 : (row.buses <= 60 ? 60 : 20);

        // --- 1. v0_dense_nr ---
        PowerFlowSolution sol_v0;
        auto t0 = Clock::now();
        for (int r = 0; r < pf_reps; ++r) {
            sol_v0 = solve_v0_dense_nr(g);
        }
        auto t1 = Clock::now();
        row.v0_us = elapsed_us(t0, t1) / pf_reps;
        row.v0_iters = sol_v0.iterations;
        auto rep_v0 = oracle::verify(g, sol_v0);
        row.v0_mismatch = rep_v0.max_mismatch_pu;
        row.v0_oracle_ok = rep_v0.all_ok;

        // --- 2. v1_sparse_nr ---
        PowerFlowSolution sol_v1;
        t0 = Clock::now();
        for (int r = 0; r < pf_reps; ++r) {
            sol_v1 = solve_v1_sparse_nr(g);
        }
        t1 = Clock::now();
        row.v1_us = elapsed_us(t0, t1) / pf_reps;
        row.v1_iters = sol_v1.iterations;
        auto rep_v1 = oracle::verify(g, sol_v1);
        row.v1_mismatch = rep_v1.max_mismatch_pu;
        row.v1_oracle_ok = rep_v1.all_ok;
        row.sparse_speedup = row.v0_us / std::max(row.v1_us, 1e-6);

        row.min_v_pu = rep_v1.min_v_pu;
        row.max_v_pu = rep_v1.max_v_pu;
        row.max_line_loading_pct = rep_v1.max_line_loading_pct;
        row.total_load_mw = rep_v1.total_load_mw;
        row.total_loss_mw = rep_v1.total_loss_mw;

        if (!row.v0_oracle_ok || !row.v1_oracle_ok) {
            std::cerr << "[ERROR] Base AC Power Flow oracle FAILED on " << g.name
                      << " (v0=" << row.v0_oracle_ok << ", v1=" << row.v1_oracle_ok
                      << ", V=[" << rep_v1.min_v_pu << "," << rep_v1.max_v_pu
                      << "], therm_viol=" << rep_v1.thermal_violations
                      << ", gen_p_viol=" << rep_v1.gen_p_violations
                      << ", gen_q_viol=" << rep_v1.gen_q_violations
                      << ", mis=" << rep_v1.max_mismatch_pu << ")\n";
            global_ok = false;
        }

        // --- 3. v2_avx2_n1_screener (1T vs 4T) ---
        const int n1_reps = (row.buses <= 30) ? 10 : (row.buses <= 60 ? 4 : 2);
        N1ScreenSummary n1_1t, n1_4t;
        t0 = Clock::now();
        for (int r = 0; r < n1_reps; ++r) {
            n1_1t = run_v2_avx2_n1_screener(g, sol_v1, 1);
        }
        t1 = Clock::now();
        row.n1_1t_ms = (elapsed_us(t0, t1) / 1000.0) / n1_reps;

        t0 = Clock::now();
        for (int r = 0; r < n1_reps; ++r) {
            n1_4t = run_v2_avx2_n1_screener(g, sol_v1, threads);
        }
        t1 = Clock::now();
        row.n1_4t_ms = (elapsed_us(t0, t1) / 1000.0) / n1_reps;

        row.n1_screened = n1_4t.screened_contingencies;
        row.n1_bridges = n1_4t.bridge_branches;
        row.n1_critical = n1_4t.critical_count;
        row.n1_oracle_kirchhoff_ok = n1_4t.oracle_kirchhoff_verified;
        row.n1_worst_loading_pct = n1_4t.worst_loading_pct;
        row.n1_lowest_v_pu = n1_4t.lowest_v_pu;
        row.n1_4t_speedup = row.n1_1t_ms / std::max(row.n1_4t_ms, 1e-6);
        row.n1_cont_per_sec = row.n1_screened / std::max(row.n1_4t_ms / 1000.0, 1e-9);

        if (row.n1_oracle_kirchhoff_ok != row.n1_screened) {
            std::cerr << "[ERROR] N-1 contingency Kirchhoff verification incomplete on "
                      << g.name << " (" << row.n1_oracle_kirchhoff_ok << "/"
                      << row.n1_screened << ")\n";
            global_ok = false;
        }

        // --- 4. v3_ac_opf_microgrid (Single-Period AC-OPF) ---
        t0 = Clock::now();
        ACOPFResult opf = solve_ac_opf(g);
        t1 = Clock::now();
        row.opf_ms = elapsed_us(t0, t1) / 1000.0;
        row.opf_base_cost = opf.base_cost_per_hr;
        row.opf_opt_cost = opf.opt_cost_per_hr;
        row.opf_savings_pct = opf.cost_savings_pct;
        row.opf_mismatch = opf.oracle_report.max_mismatch_pu;
        row.opf_oracle_ok = opf.oracle_report.all_ok;

        if (!row.opf_oracle_ok) {
            std::cerr << "[ERROR] AC-OPF oracle FAILED on " << g.name
                      << " (mis=" << opf.oracle_report.max_mismatch_pu
                      << ", v_viol=" << opf.oracle_report.voltage_violations
                      << ", t_viol=" << opf.oracle_report.thermal_violations
                      << ", gp_viol=" << opf.oracle_report.gen_p_violations
                      << ", gq_viol=" << opf.oracle_report.gen_q_violations << ")\n";
            global_ok = false;
        }

        rows.push_back(row);

        std::cout << std::fixed << std::setprecision(2);
        std::cout << "[" << row.grid_name << "] (" << row.buses << " buses, "
                  << row.branches << " branches, " << row.gens << " gens)\n";
        std::cout << "  PF  v0_dense:  " << std::setw(8) << row.v0_us << " us (" << row.v0_iters
                  << " it) | v1_sparse: " << std::setw(7) << row.v1_us << " us (" << row.v1_iters
                  << " it) | Speedup: " << row.sparse_speedup << "x | Oracle: "
                  << (row.v1_oracle_ok ? "PASS" : "FAIL")
                  << " (mis=" << std::scientific << std::setprecision(2) << row.v1_mismatch << ")\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "  N-1 Screener:  " << row.n1_screened << " non-bridge ("
                  << row.n1_bridges << " bridges) | Critical: " << row.n1_critical
                  << " | 1T: " << row.n1_1t_ms << " ms | 4T: " << row.n1_4t_ms
                  << " ms (" << row.n1_4t_speedup << "x, " << std::setprecision(0)
                  << row.n1_cont_per_sec << " cont/s) | Oracle: "
                  << row.n1_oracle_kirchhoff_ok << "/" << row.n1_screened << "\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "  AC-OPF:        $" << row.opf_base_cost << "/hr -> $"
                  << row.opf_opt_cost << "/hr (-" << row.opf_savings_pct << "%) in "
                  << row.opf_ms << " ms | Oracle: "
                  << (row.opf_oracle_ok ? "PASS" : "FAIL") << "\n\n";
    }

    // --- 5. AI Data-Center 100 MW Microgrid + 4-Hour Battery Dispatch (24h) ---
    auto mc = data::make_ieee30_ai_microgrid();
    auto t0 = Clock::now();
    MicrogridDispatchResult mg = solve_ai_microgrid_opf(mc, threads);
    auto t1 = Clock::now();
    const double mg_ms = elapsed_us(t0, t1) / 1000.0;

    if (mg.hours_oracle_verified != mc.horizon_hours) {
        std::cerr << "[ERROR] AI Data-Center Microgrid oracle verification incomplete ("
                  << mg.hours_oracle_verified << "/" << mc.horizon_hours << ")\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "[IEEE-30 + 100 MW AI Data-Center Microgrid + 4-Hour (400 MWh) BESS — 24h Co-OPF]\n";
    std::cout << "  Daily Cost:    $" << mg.no_bess_daily_cost << " (No BESS) -> $"
              << mg.with_bess_daily_cost << " (With BESS) | Savings: $"
              << mg.daily_savings_usd << "/day (-" << mg.daily_savings_pct << "%)\n";
    std::cout << "  Peak Shaving:  " << mg.peak_dc_net_before_mw << " MW -> "
              << mg.peak_dc_net_after_mw << " MW (Shaved: " << mg.peak_shaved_mw << " MW)\n";
    std::cout << "  Max Line Load: " << mg.max_line_loading_before_pct << "% -> "
              << mg.max_line_loading_after_pct << "% | BESS Discharge: "
              << mg.total_bess_discharge_mwh << " MWh | Final SoC: "
              << mg.final_soc_mwh << " MWh\n";
    std::cout << "  Runtime (4T):  " << mg_ms << " ms | Oracle Verified: "
              << mg.hours_oracle_verified << "/24 hours (worst mis="
              << std::scientific << std::setprecision(2) << mg.worst_kirchhoff_mismatch_pu << ")\n\n";

    // Write results/leaderboard_grid_4t.json
    std::ofstream ofs("results/leaderboard_grid_4t.json");
    if (!ofs) {
        std::cerr << "[ERROR] Cannot open results/leaderboard_grid_4t.json for writing\n";
        return 1;
    }
    ofs << std::fixed << std::setprecision(6);
    ofs << "{\n";
    ofs << "  \"engine\": \"NorthStar-Grid v1.0.0\",\n";
    ofs << "  \"omp_threads\": " << threads << ",\n";
    ofs << "  \"oracle_tol_pu\": 1e-8,\n";
    ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";
    ofs << "  \"ieee_grids\": [\n";
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        ofs << "    {\n";
        ofs << "      \"grid\": \"" << r.grid_name << "\",\n";
        ofs << "      \"buses\": " << r.buses << ",\n";
        ofs << "      \"branches\": " << r.branches << ",\n";
        ofs << "      \"generators\": " << r.gens << ",\n";
        ofs << "      \"v0_dense_nr_us\": " << r.v0_us << ",\n";
        ofs << "      \"v1_sparse_nr_us\": " << r.v1_us << ",\n";
        ofs << "      \"sparse_speedup_x\": " << r.sparse_speedup << ",\n";
        ofs << "      \"pf_iterations\": " << r.v1_iters << ",\n";
        ofs << "      \"pf_max_mismatch_pu\": " << std::scientific << r.v1_mismatch << std::fixed << ",\n";
        ofs << "      \"pf_oracle_ok\": " << (r.v1_oracle_ok ? "true" : "false") << ",\n";
        ofs << "      \"min_v_pu\": " << r.min_v_pu << ",\n";
        ofs << "      \"max_v_pu\": " << r.max_v_pu << ",\n";
        ofs << "      \"max_line_loading_pct\": " << r.max_line_loading_pct << ",\n";
        ofs << "      \"total_load_mw\": " << r.total_load_mw << ",\n";
        ofs << "      \"total_loss_mw\": " << r.total_loss_mw << ",\n";
        ofs << "      \"n1_non_bridge_screened\": " << r.n1_screened << ",\n";
        ofs << "      \"n1_bridges_skipped\": " << r.n1_bridges << ",\n";
        ofs << "      \"n1_critical_contingencies\": " << r.n1_critical << ",\n";
        ofs << "      \"n1_oracle_kirchhoff_ok\": " << r.n1_oracle_kirchhoff_ok << ",\n";
        ofs << "      \"n1_worst_loading_pct\": " << r.n1_worst_loading_pct << ",\n";
        ofs << "      \"n1_1t_ms\": " << r.n1_1t_ms << ",\n";
        ofs << "      \"n1_4t_ms\": " << r.n1_4t_ms << ",\n";
        ofs << "      \"n1_4t_speedup_x\": " << r.n1_4t_speedup << ",\n";
        ofs << "      \"n1_contingencies_per_sec\": " << r.n1_cont_per_sec << ",\n";
        ofs << "      \"ac_opf_base_cost_per_hr\": " << r.opf_base_cost << ",\n";
        ofs << "      \"ac_opf_opt_cost_per_hr\": " << r.opf_opt_cost << ",\n";
        ofs << "      \"ac_opf_savings_pct\": " << r.opf_savings_pct << ",\n";
        ofs << "      \"ac_opf_ms\": " << r.opf_ms << ",\n";
        ofs << "      \"ac_opf_max_mismatch_pu\": " << std::scientific << r.opf_mismatch << std::fixed << ",\n";
        ofs << "      \"ac_opf_oracle_ok\": " << (r.opf_oracle_ok ? "true" : "false") << "\n";
        ofs << "    }" << (i + 1 < rows.size() ? "," : "") << "\n";
    }
    ofs << "  ],\n";
    ofs << "  \"ai_datacenter_microgrid\": {\n";
    ofs << "    \"host_grid\": \"IEEE-30\",\n";
    ofs << "    \"dc_bus_1based\": " << (mc.dc_bus + 1) << ",\n";
    ofs << "    \"ai_peak_load_mw\": " << mg.peak_dc_net_before_mw << ",\n";
    ofs << "    \"bess_power_mw\": " << mc.bess_p_max_mw << ",\n";
    ofs << "    \"bess_energy_mwh\": " << mc.bess_e_max_mwh << ",\n";
    ofs << "    \"no_bess_daily_cost_usd\": " << mg.no_bess_daily_cost << ",\n";
    ofs << "    \"with_bess_daily_cost_usd\": " << mg.with_bess_daily_cost << ",\n";
    ofs << "    \"daily_savings_usd\": " << mg.daily_savings_usd << ",\n";
    ofs << "    \"daily_savings_pct\": " << mg.daily_savings_pct << ",\n";
    ofs << "    \"peak_dc_net_after_mw\": " << mg.peak_dc_net_after_mw << ",\n";
    ofs << "    \"peak_shaved_mw\": " << mg.peak_shaved_mw << ",\n";
    ofs << "    \"max_line_loading_before_pct\": " << mg.max_line_loading_before_pct << ",\n";
    ofs << "    \"max_line_loading_after_pct\": " << mg.max_line_loading_after_pct << ",\n";
    ofs << "    \"total_bess_discharge_mwh\": " << mg.total_bess_discharge_mwh << ",\n";
    ofs << "    \"final_soc_mwh\": " << mg.final_soc_mwh << ",\n";
    ofs << "    \"runtime_4t_ms\": " << mg_ms << ",\n";
    ofs << "    \"hours_oracle_verified\": " << mg.hours_oracle_verified << ",\n";
    ofs << "    \"worst_kirchhoff_mismatch_pu\": " << std::scientific << mg.worst_kirchhoff_mismatch_pu << std::fixed << "\n";
    ofs << "  }\n";
    ofs << "}\n";
    ofs.close();

    if (!global_ok) {
        std::cerr << "[FAIL] One or more oracle verification gates failed!\n";
        return 1;
    }
    std::cout << "ALL 4T BENCHMARK & FROZEN ORACLE VERIFICATION GATES PASSED.\n";
    return 0;
}
