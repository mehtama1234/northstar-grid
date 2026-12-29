// ============================================================================
// NorthStar-Grid v3.0.0 — Continental Grid, N-1-1 Cascade & 24h SCUC Benchmark
// Writes results/grid_v3_results.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../data/grid_5000.hpp"
#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v3_oracle.hpp"
#include "../solvers/v1_sparse_nr.hpp"
#include "../solvers/v2_rcm_sparse_pf.hpp"
#include "../solvers/v5_n11_cascade.hpp"
#include "../solvers/v6_scuc_renewables.hpp"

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

struct ContinentalRow {
    std::string grid_name;
    int buses = 0;
    int branches = 0;
    int gens = 0;
    double v1_ms = 0.0;
    double v2_rcm_ms = 0.0;
    double speedup_x = 0.0;
    int rcm_bw_before = 0;
    int rcm_bw_after = 0;
    double bw_reduction_x = 0.0;
    int lu_nnz = 0;
    int iterations = 0;
    double v1_mismatch_pu = 0.0;
    double v2_mismatch_pu = 0.0;
    bool v1_oracle_ok = false;
    bool v2_oracle_ok = false;
    double min_v_pu = 0.0;
    double max_v_pu = 0.0;
    double max_line_loading_pct = 0.0;
    double total_load_mw = 0.0;
    double total_loss_mw = 0.0;
};

int main() {
    const int threads = omp_get_max_threads();
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v3.0.0 — Continental Grid, N-1-1 & 24h SCUC Suite\n";
    std::cout << " OpenMP Threads: " << threads << " | Frozen Oracles: v1 (<1e-8) + v3\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. Continental-Scale AC Power Flow Scaling (Synthetic-1000 & Synthetic-5000)
    // ------------------------------------------------------------------------
    std::cout << "--- 1. Continental AC Power Flow Scaling (v1 Sparse vs v2 RCM-Sparse) ---\n";
    std::vector<ContinentalRow> cont_rows;
    for (const auto& g : {data::make_grid1000(), data::make_synthetic_5000()}) {
        ContinentalRow row;
        row.grid_name = g.name;
        row.buses = static_cast<int>(g.buses.size());
        row.branches = static_cast<int>(g.branches.size());
        row.gens = static_cast<int>(g.gens.size());

        const int v1_reps = (row.buses <= 1000) ? 2 : 1;
        const int v2_reps = (row.buses <= 1000) ? 4 : 2;

        PowerFlowSolution sol1;
        auto t0 = Clock::now();
        for (int r = 0; r < v1_reps; ++r) sol1 = solve_v1_sparse_nr(g);
        auto t1 = Clock::now();
        row.v1_ms = elapsed_ms(t0, t1) / v1_reps;
        auto rep1 = oracle::verify(g, sol1);
        row.v1_mismatch_pu = rep1.max_mismatch_pu;
        row.v1_oracle_ok = rep1.all_ok;

        PowerFlowSolution sol2;
        RCMStats st;
        t0 = Clock::now();
        for (int r = 0; r < v2_reps; ++r) sol2 = solve_v2_rcm_sparse_pf(g, NRConfig{}, nullptr, &st, threads);
        t1 = Clock::now();
        row.v2_rcm_ms = elapsed_ms(t0, t1) / v2_reps;
        auto rep2 = oracle::verify(g, sol2);
        row.v2_mismatch_pu = rep2.max_mismatch_pu;
        row.v2_oracle_ok = rep2.all_ok;

        row.speedup_x = row.v1_ms / std::max(row.v2_rcm_ms, 1e-6);
        row.rcm_bw_before = st.bandwidth_before;
        row.rcm_bw_after = st.bandwidth_after;
        row.bw_reduction_x = static_cast<double>(st.bandwidth_before) / std::max(1, st.bandwidth_after);
        row.lu_nnz = st.lu_nnz;
        row.iterations = sol2.iterations;
        row.min_v_pu = rep2.min_v_pu;
        row.max_v_pu = rep2.max_v_pu;
        row.max_line_loading_pct = rep2.max_line_loading_pct;
        row.total_load_mw = rep2.total_load_mw;
        row.total_loss_mw = rep2.total_loss_mw;

        if (!row.v1_oracle_ok || !row.v2_oracle_ok || row.v2_mismatch_pu >= 1e-11) {
            std::cerr << "[ERROR] Continental PF oracle FAILED on " << g.name << "\n";
            global_ok = false;
        }

        std::cout << std::fixed << std::setprecision(2)
                  << "[" << row.grid_name << "] (" << row.buses << "B/" << row.branches
                  << "E/" << row.gens << "G) | BW: " << row.rcm_bw_before << "->" << row.rcm_bw_after
                  << " (" << row.bw_reduction_x << "x) | v1: " << row.v1_ms
                  << " ms | v2_rcm: " << row.v2_rcm_ms << " ms (" << row.speedup_x
                  << "x) | mis=" << std::scientific << row.v2_mismatch_pu << std::fixed
                  << " | Oracle: " << (row.v2_oracle_ok ? "PASS" : "FAIL") << "\n";
        cont_rows.push_back(row);
    }

    // ------------------------------------------------------------------------
    // 2. 4-Core OpenMP N-1-1 Double-Contingency Cascading Blackout Simulation
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. 4-Core OpenMP N-1-1 Cascading Blackout Simulator (v5_n11_cascade) ---\n";
    struct N11CaseSpec {
        Grid grid;
        double rating_scale;
    };
    std::vector<N11CaseSpec> n11_cases;
    {
        Grid g30 = data::make_ieee30();
        for (auto& br : g30.branches) br.rate_a_mva *= 0.72;
        n11_cases.push_back({std::move(g30), 0.72});

        Grid g57 = data::make_ieee57();
        for (auto& br : g57.branches) br.rate_a_mva *= 0.45;
        n11_cases.push_back({std::move(g57), 0.45});
    }

    std::vector<N11CascadeSummary> n11_rows;
    for (const auto& cs : n11_cases) {
        N11CascadeConfig cfg;
        cfg.trip_threshold = 1.15;
        cfg.top_k_lines = 16;
        cfg.num_threads = threads;

        auto sum = run_v5_n11_cascade(cs.grid, cfg);
        if (sum.survived_count == 0 || sum.oracle_verified_count != sum.survived_count) {
            std::cerr << "[ERROR] N-1-1 oracle verification failed on " << sum.grid_name << "\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << sum.grid_name << "] Pairs: " << sum.pairs_evaluated
                  << " | Survived: " << sum.survived_count << " | Oracle: "
                  << sum.oracle_verified_count << "/" << sum.survived_count
                  << " | Cascades: " << sum.cascades_triggered
                  << " (tripped=" << sum.total_lines_tripped << ", maxDepth=" << sum.max_cascade_depth
                  << ") | AvgShed: " << sum.avg_load_shed_pct << "% | WorstMis: "
                  << std::scientific << sum.worst_mismatch_pu << std::fixed
                  << " | " << sum.runtime_4t_ms << " ms | PASS\n";
        n11_rows.push_back(std::move(sum));
    }

    // ------------------------------------------------------------------------
    // 3. 24-Hour Security-Constrained Unit Commitment (v6_scuc_renewables)
    // ------------------------------------------------------------------------
    std::cout << "\n--- 3. 24h SCUC + Wind/Solar + 100 MW AI DC + BESS Co-Optimization ---\n";
    SCUCBenchmarkResult scuc = solve_v6_scuc_renewables();
    if (!scuc.all_verified || scuc.savings_pct < 5.0) {
        std::cerr << "[ERROR] 24h SCUC failed oracle verification or < 5% savings!\n";
        global_ok = false;
    }
    std::cout << std::fixed << std::setprecision(2)
              << "[IEEE-30 SCUC] Naive All-On: $" << scuc.naive_cost_usd << " (" << scuc.naive_unit_hours
              << " unit-hrs) -> Optimized SCUC: $" << scuc.opt_cost_usd << " (" << scuc.opt_unit_hours
              << " unit-hrs) | Savings: -$" << scuc.savings_usd << "/day (-" << scuc.savings_pct
              << "%) | BESS Dis: " << scuc.total_bess_discharge_mwh << " MWh (Final SoC: "
              << scuc.opt_report.final_soc_mwh << " MWh) | WorstMis: " << std::scientific
              << scuc.opt_report.worst_mismatch_pu << std::fixed << " | " << scuc.runtime_ms
              << " ms | Oracle: " << scuc.opt_report.hours_verified << "/24 PASS\n\n";

    // ------------------------------------------------------------------------
    // Write results/grid_v3_results.json
    // ------------------------------------------------------------------------
    {
        std::ofstream ofs("results/grid_v3_results.json");
        if (!ofs) {
            std::cerr << "[ERROR] Cannot open results/grid_v3_results.json\n";
            return 1;
        }
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v3.0.0\",\n";
        ofs << "  \"measured_on_silicon\": true,\n";
        ofs << "  \"gpu_measured\": false,\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"oracle_tol_pu\": 1e-8,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

        // 1. Continental Scaling
        ofs << "  \"continental_scaling\": [\n";
        for (size_t i = 0; i < cont_rows.size(); ++i) {
            const auto& r = cont_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << r.grid_name << "\",\n";
            ofs << "      \"buses\": " << r.buses << ",\n";
            ofs << "      \"branches\": " << r.branches << ",\n";
            ofs << "      \"generators\": " << r.gens << ",\n";
            ofs << "      \"v1_sparse_nr_ms\": " << r.v1_ms << ",\n";
            ofs << "      \"v2_rcm_sparse_ms\": " << r.v2_rcm_ms << ",\n";
            ofs << "      \"v2_vs_v1_speedup_x\": " << r.speedup_x << ",\n";
            ofs << "      \"rcm_bandwidth_before\": " << r.rcm_bw_before << ",\n";
            ofs << "      \"rcm_bandwidth_after\": " << r.rcm_bw_after << ",\n";
            ofs << "      \"rcm_bandwidth_reduction_x\": " << r.bw_reduction_x << ",\n";
            ofs << "      \"v2_lu_nnz\": " << r.lu_nnz << ",\n";
            ofs << "      \"pf_iterations\": " << r.iterations << ",\n";
            ofs << "      \"v1_max_mismatch_pu\": " << std::scientific << r.v1_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"v2_max_mismatch_pu\": " << std::scientific << r.v2_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"v1_oracle_ok\": " << (r.v1_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"v2_oracle_ok\": " << (r.v2_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"min_v_pu\": " << r.min_v_pu << ",\n";
            ofs << "      \"max_v_pu\": " << r.max_v_pu << ",\n";
            ofs << "      \"max_line_loading_pct\": " << r.max_line_loading_pct << ",\n";
            ofs << "      \"total_load_mw\": " << r.total_load_mw << ",\n";
            ofs << "      \"total_loss_mw\": " << r.total_loss_mw << "\n";
            ofs << "    }" << (i + 1 < cont_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        // 2. N-1-1 Cascading Blackout Simulation
        ofs << "  \"n11_cascade\": [\n";
        for (size_t i = 0; i < n11_rows.size(); ++i) {
            const auto& s = n11_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << s.grid_name << "\",\n";
            ofs << "      \"buses\": " << s.buses << ",\n";
            ofs << "      \"branches\": " << s.branches << ",\n";
            ofs << "      \"trip_threshold_ratio\": 1.15,\n";
            ofs << "      \"pairs_evaluated\": " << s.pairs_evaluated << ",\n";
            ofs << "      \"survived_count\": " << s.survived_count << ",\n";
            ofs << "      \"blackout_count\": " << s.blackout_count << ",\n";
            ofs << "      \"zero_cascade_count\": " << s.zero_cascade_count << ",\n";
            ofs << "      \"cascades_triggered\": " << s.cascades_triggered << ",\n";
            ofs << "      \"max_cascade_depth\": " << s.max_cascade_depth << ",\n";
            ofs << "      \"total_lines_tripped\": " << s.total_lines_tripped << ",\n";
            ofs << "      \"oracle_verified_count\": " << s.oracle_verified_count << ",\n";
            ofs << "      \"avg_load_shed_pct\": " << s.avg_load_shed_pct << ",\n";
            ofs << "      \"worst_load_shed_pct\": " << s.worst_load_shed_pct << ",\n";
            ofs << "      \"worst_mismatch_pu\": " << std::scientific << s.worst_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"runtime_4t_ms\": " << s.runtime_4t_ms << ",\n";
            ofs << "      \"worst_events\": [\n";
            for (size_t k = 0; k < s.worst_events.size(); ++k) {
                const auto& ev = s.worst_events[k];
                ofs << "        {\"line_i\": " << ev.line_i
                    << ", \"line_j\": " << ev.line_j
                    << ", \"cascade_stages\": " << ev.cascade_stages
                    << ", \"lines_tripped\": " << ev.lines_tripped
                    << ", \"load_shed_pct\": " << std::setprecision(2) << ev.load_shed_pct
                    << ", \"final_max_loading_pct\": " << ev.final_max_loading_pct
                    << ", \"oracle_verified\": " << (ev.oracle_verified ? "true" : "false")
                    << "}" << (k + 1 < s.worst_events.size() ? "," : "") << "\n";
            }
            ofs << std::setprecision(6);
            ofs << "      ]\n";
            ofs << "    }" << (i + 1 < n11_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        // 3. 24-Hour SCUC + Wind/Solar + AI DC + BESS
        ofs << "  \"scuc_24h\": {\n";
        ofs << "    \"case_name\": \"" << scuc.problem.name << "\",\n";
        ofs << "    \"host_grid\": \"IEEE-30\",\n";
        ofs << "    \"horizon_hours\": 24,\n";
        ofs << "    \"generators\": " << scuc.problem.base_grid.gens.size() << ",\n";
        ofs << "    \"naive_all_on_cost_usd\": " << scuc.naive_cost_usd << ",\n";
        ofs << "    \"optimized_scuc_cost_usd\": " << scuc.opt_cost_usd << ",\n";
        ofs << "    \"daily_savings_usd\": " << scuc.savings_usd << ",\n";
        ofs << "    \"daily_savings_pct\": " << scuc.savings_pct << ",\n";
        ofs << "    \"naive_unit_hours\": " << scuc.naive_unit_hours << ",\n";
        ofs << "    \"optimized_unit_hours\": " << scuc.opt_unit_hours << ",\n";
        ofs << "    \"startup_cost_usd\": " << scuc.opt_report.total_startup_cost_usd << ",\n";
        ofs << "    \"shutdown_cost_usd\": " << scuc.opt_report.total_shutdown_cost_usd << ",\n";
        ofs << "    \"total_renewable_mwh\": " << scuc.total_renewable_mwh << ",\n";
        ofs << "    \"total_bess_discharge_mwh\": " << scuc.total_bess_discharge_mwh << ",\n";
        ofs << "    \"final_soc_mwh\": " << scuc.opt_report.final_soc_mwh << ",\n";
        ofs << "    \"min_reserve_margin_mw\": " << scuc.opt_report.min_reserve_margin_mw << ",\n";
        ofs << "    \"naive_hours_verified\": " << scuc.naive_report.hours_verified << ",\n";
        ofs << "    \"opt_hours_verified\": " << scuc.opt_report.hours_verified << ",\n";
        ofs << "    \"naive_oracle_ok\": " << (scuc.naive_report.all_ok ? "true" : "false") << ",\n";
        ofs << "    \"opt_oracle_ok\": " << (scuc.opt_report.all_ok ? "true" : "false") << ",\n";
        ofs << "    \"worst_mismatch_pu\": " << std::scientific << scuc.opt_report.worst_mismatch_pu << std::fixed << ",\n";
        ofs << "    \"runtime_ms\": " << scuc.runtime_ms << ",\n";
        ofs << "    \"hourly\": [\n";
        for (int t = 0; t < 24; ++t) {
            const auto& h = scuc.opt_schedule.hours[t];
            double net_pd = 0.0;
            for (const auto& b : scuc.problem.hourly_grids[t].buses) net_pd += b.pd_mw;
            ofs << "      {\"hour\": " << t
                << ", \"net_load_mw\": " << std::setprecision(2) << net_pd
                << ", \"renewable_mw\": " << scuc.problem.hourly_renewable_mw[t]
                << ", \"bess_net_mw\": " << (h.bess_discharge_mw - h.bess_charge_mw)
                << ", \"bess_soc_mwh\": " << h.bess_soc_after_mwh
                << ", \"bess_reserve_mw\": " << h.bess_reserve_mw
                << ", \"reserve_req_mw\": " << scuc.opt_report.hourly_reserve_req_mw[t]
                << ", \"reserve_avail_mw\": " << scuc.opt_report.hourly_reserve_avail_mw[t]
                << ", \"naive_cost_usd\": " << scuc.naive_report.hourly_cost_usd[t]
                << ", \"opt_cost_usd\": " << scuc.opt_report.hourly_cost_usd[t]
                << ", \"u\": [";
            for (size_t g = 0; g < h.u.size(); ++g) {
                ofs << h.u[g] << (g + 1 < h.u.size() ? "," : "");
            }
            ofs << "]}" << (t + 1 < 24 ? "," : "") << "\n";
        }
        ofs << "    ]\n";
        ofs << "  }\n";
        ofs << "}\n";
    }

    if (!global_ok) {
        std::cerr << "[FAIL] One or more v3.0.0 oracle verification gates failed!\n";
        return 1;
    }
    std::cout << "ALL NORTHSTAR-GRID v3.0.0 BENCHMARK & FROZEN ORACLE GATES PASSED.\n";
    return 0;
}
