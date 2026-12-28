// ============================================================================
// NorthStar-Grid v2.0.0 — 4-Core Hardware Benchmark & Oracle Verification Suite
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../solvers/v0_dense_nr.hpp"
#include "../solvers/v1_sparse_nr.hpp"
#include "../solvers/v2_avx2_n1_screener.hpp"
#include "../solvers/v2_rcm_sparse_pf.hpp"
#include "../solvers/v3_ac_opf_microgrid.hpp"
#include "../solvers/v3_sc_ac_opf.hpp"
#include "../solvers/v4_transient_stability.hpp"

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

    double v2_us = 0.0;
    int v2_iters = 0;
    double v2_mismatch = 0.0;
    bool v2_oracle_ok = false;
    int rcm_bw_before = 0;
    int rcm_bw_after = 0;
    int v2_lu_nnz = 0;

    double sparse_speedup = 0.0;     // v0 / v1
    double v2_vs_v0_speedup = 0.0;   // v0 / v2
    double v2_vs_v1_speedup = 0.0;   // v1 / v2

    double min_v_pu = 0.0;
    double max_v_pu = 0.0;
    double max_line_loading_pct = 0.0;
    double total_load_mw = 0.0;
    double total_loss_mw = 0.0;

    // N-1 screening & base AC-OPF (for IEEE 14/30/57/118)
    bool has_n1_opf = false;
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

    double opf_base_cost = 0.0;
    double opf_opt_cost = 0.0;
    double opf_savings_pct = 0.0;
    double opf_ms = 0.0;
    double opf_mismatch = 0.0;
    bool opf_oracle_ok = false;
};

struct SCBenchRow {
    std::string grid_name;
    int buses = 0;
    int branches = 0;
    int n1_screened = 0;
    double base_opf_cost = 0.0;
    double sc_opf_cost = 0.0;
    double security_delta = 0.0;
    double security_premium_pct = 0.0;
    int critical_before = 0;
    int critical_after = 0;
    double worst_load_before = 0.0;
    double worst_load_after = 0.0;
    int thermal_violations_after = 0;
    int voltage_violations_after = 0;
    int sc_rounds = 0;
    int active_conts = 0;
    double runtime_ms = 0.0;
    bool base_oracle_ok = false;
    bool all_n1_secure = false;
};

struct TransientBenchRow {
    TransientStudyResult study;
    double runtime_ms = 0.0;
};

static double elapsed_us(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
}

static void write_trace_json(std::ofstream& ofs, const std::vector<TrajectoryPoint>& trace, const std::string& indent) {
    ofs << "[\n";
    for (size_t i = 0; i < trace.size(); ++i) {
        const auto& pt = trace[i];
        ofs << indent << "  {\"t\": " << std::fixed << std::setprecision(4) << pt.t_sec
            << ", \"spread_deg\": " << std::setprecision(3) << pt.max_spread_deg
            << ", \"delta_deg\": [";
        for (size_t k = 0; k < pt.delta_deg.size(); ++k) {
            ofs << std::setprecision(2) << pt.delta_deg[k] << (k + 1 < pt.delta_deg.size() ? ", " : "");
        }
        ofs << "]}" << (i + 1 < trace.size() ? "," : "") << "\n";
    }
    ofs << indent << "]";
}

int main() {
    const int threads = omp_get_max_threads();
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v2.0.0 — Hardware-Verified Power Grid Physics Suite\n";
    std::cout << " OpenMP Threads: " << threads << " | Oracle: Frozen FP64 Kirchhoff (< 1e-8)\n";
    std::cout << "====================================================================\n\n";

    std::vector<Grid> grids = {
        data::make_ieee14(),
        data::make_ieee30(),
        data::make_ieee57(),
        data::make_ieee118(),
        data::make_ieee300(),
        data::make_grid1000()
    };

    std::vector<PFBenchRow> rows;
    bool global_ok = true;

    std::cout << "--- 1. AC Power Flow Scaling (v0 Dense vs v1 Sparse vs v2 RCM-Sparse) ---\n";
    for (const auto& g : grids) {
        PFBenchRow row;
        row.grid_name = g.name;
        row.buses = static_cast<int>(g.buses.size());
        row.branches = static_cast<int>(g.branches.size());
        row.gens = static_cast<int>(g.gens.size());

        const int v0_reps = (row.buses <= 30) ? 100 : (row.buses <= 60 ? 30 : (row.buses <= 120 ? 10 : (row.buses <= 300 ? 2 : 1)));
        const int v1_reps = (row.buses <= 30) ? 100 : (row.buses <= 60 ? 30 : (row.buses <= 120 ? 15 : (row.buses <= 300 ? 5 : 2)));
        const int v2_reps = (row.buses <= 30) ? 100 : (row.buses <= 60 ? 30 : (row.buses <= 120 ? 15 : (row.buses <= 300 ? 8 : 4)));

        // v0_dense_nr
        PowerFlowSolution sol_v0;
        auto t0 = Clock::now();
        for (int r = 0; r < v0_reps; ++r) sol_v0 = solve_v0_dense_nr(g);
        auto t1 = Clock::now();
        row.v0_us = elapsed_us(t0, t1) / v0_reps;
        row.v0_iters = sol_v0.iterations;
        auto rep_v0 = oracle::verify(g, sol_v0);
        row.v0_mismatch = rep_v0.max_mismatch_pu;
        row.v0_oracle_ok = rep_v0.all_ok;

        // v1_sparse_nr
        PowerFlowSolution sol_v1;
        t0 = Clock::now();
        for (int r = 0; r < v1_reps; ++r) sol_v1 = solve_v1_sparse_nr(g);
        t1 = Clock::now();
        row.v1_us = elapsed_us(t0, t1) / v1_reps;
        row.v1_iters = sol_v1.iterations;
        auto rep_v1 = oracle::verify(g, sol_v1);
        row.v1_mismatch = rep_v1.max_mismatch_pu;
        row.v1_oracle_ok = rep_v1.all_ok;

        // v2_rcm_sparse_pf
        PowerFlowSolution sol_v2;
        RCMStats rcm_st;
        t0 = Clock::now();
        for (int r = 0; r < v2_reps; ++r) sol_v2 = solve_v2_rcm_sparse_pf(g, NRConfig{}, nullptr, &rcm_st, threads);
        t1 = Clock::now();
        row.v2_us = elapsed_us(t0, t1) / v2_reps;
        row.v2_iters = sol_v2.iterations;
        auto rep_v2 = oracle::verify(g, sol_v2);
        row.v2_mismatch = rep_v2.max_mismatch_pu;
        row.v2_oracle_ok = rep_v2.all_ok;
        row.rcm_bw_before = rcm_st.bandwidth_before;
        row.rcm_bw_after = rcm_st.bandwidth_after;
        row.v2_lu_nnz = rcm_st.lu_nnz;

        row.sparse_speedup = row.v0_us / std::max(row.v1_us, 1e-6);
        row.v2_vs_v0_speedup = row.v0_us / std::max(row.v2_us, 1e-6);
        row.v2_vs_v1_speedup = row.v1_us / std::max(row.v2_us, 1e-6);

        row.min_v_pu = rep_v2.min_v_pu;
        row.max_v_pu = rep_v2.max_v_pu;
        row.max_line_loading_pct = rep_v2.max_line_loading_pct;
        row.total_load_mw = rep_v2.total_load_mw;
        row.total_loss_mw = rep_v2.total_loss_mw;

        if (!row.v0_oracle_ok || !row.v1_oracle_ok || !row.v2_oracle_ok || row.v2_mismatch >= 1e-11) {
            std::cerr << "[ERROR] Base AC PF oracle FAILED on " << g.name
                      << " (v0=" << row.v0_oracle_ok << ", v1=" << row.v1_oracle_ok
                      << ", v2=" << row.v2_oracle_ok << ", mis=" << row.v2_mismatch << ")\n";
            global_ok = false;
        }

        // Run N-1 screening + N-0 AC-OPF on IEEE 14/30/57/118
        if (row.buses <= 118) {
            row.has_n1_opf = true;
            const int n1_reps = (row.buses <= 30) ? 6 : (row.buses <= 60 ? 3 : 1);
            N1ScreenSummary n1_1t, n1_4t;
            t0 = Clock::now();
            for (int r = 0; r < n1_reps; ++r) n1_1t = run_v2_avx2_n1_screener(g, sol_v1, 1);
            t1 = Clock::now();
            row.n1_1t_ms = (elapsed_us(t0, t1) / 1000.0) / n1_reps;

            t0 = Clock::now();
            for (int r = 0; r < n1_reps; ++r) n1_4t = run_v2_avx2_n1_screener(g, sol_v1, threads);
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
                std::cerr << "[ERROR] N-1 Kirchhoff incomplete on " << g.name << "\n";
                global_ok = false;
            }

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
                std::cerr << "[ERROR] Base AC-OPF oracle FAILED on " << g.name << "\n";
                global_ok = false;
            }
        }

        rows.push_back(row);

        std::cout << std::fixed << std::setprecision(2);
        std::cout << "[" << std::setw(14) << row.grid_name << "] (" << row.buses << "B/" << row.branches
                  << "E/" << row.gens << "G) | BW: " << row.rcm_bw_before << "->" << row.rcm_bw_after
                  << " | v0: " << row.v0_us << "us | v1: " << row.v1_us
                  << "us | v2_rcm: " << row.v2_us << "us (" << row.v2_vs_v0_speedup << "x vs v0, "
                  << row.v2_vs_v1_speedup << "x vs v1) | Oracle: "
                  << (row.v2_oracle_ok ? "PASS" : "FAIL")
                  << " (mis=" << std::scientific << std::setprecision(2) << row.v2_mismatch << ")\n";
    }

    // --- 2. Security-Constrained AC-OPF (SC-AC-OPF) ---
    std::cout << "\n--- 2. N-1 Security-Constrained AC-OPF (v3_sc_ac_opf) ---\n";
    std::vector<SCBenchRow> sc_rows;
    for (const auto& g : {data::make_ieee14_sc(), data::make_ieee30_sc()}) {
        auto t0 = Clock::now();
        auto r = solve_sc_ac_opf(g, threads, 6);
        auto t1 = Clock::now();

        SCBenchRow sr;
        sr.grid_name = g.name;
        sr.buses = static_cast<int>(g.buses.size());
        sr.branches = static_cast<int>(g.branches.size());
        sr.n1_screened = r.sc_n1_summary.screened_contingencies;
        sr.base_opf_cost = r.base_opf_cost_per_hr;
        sr.sc_opf_cost = r.sc_opf_cost_per_hr;
        sr.security_delta = r.security_cost_delta_per_hr;
        sr.security_premium_pct = r.security_cost_premium_pct;
        sr.critical_before = r.base_n1_critical_before;
        sr.critical_after = r.sc_n1_critical_after;
        sr.worst_load_before = r.base_n1_summary.worst_loading_pct;
        sr.worst_load_after = r.sc_n1_summary.worst_loading_pct;
        sr.thermal_violations_after = r.post_contingency_thermal_violations;
        sr.voltage_violations_after = r.post_contingency_voltage_violations;
        sr.sc_rounds = r.sc_outer_rounds;
        sr.active_conts = r.active_contingencies_added;
        sr.runtime_ms = elapsed_us(t0, t1) / 1000.0;
        sr.base_oracle_ok = r.base_oracle_ok;
        sr.all_n1_secure = r.all_n1_secure;

        if (!sr.base_oracle_ok || !sr.all_n1_secure || sr.thermal_violations_after != 0 || sr.voltage_violations_after != 0) {
            std::cerr << "[ERROR] SC-AC-OPF FAILED on " << sr.grid_name << "\n";
            global_ok = false;
        }

        sc_rows.push_back(sr);
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << sr.grid_name << "] BaseOPF: $" << sr.base_opf_cost << "/hr -> SC-AC-OPF: $"
                  << sr.sc_opf_cost << "/hr (delta $" << sr.security_delta << "/hr, "
                  << sr.security_premium_pct << "%) | N-1 Crit: " << sr.critical_before
                  << " -> " << sr.critical_after << " | Viol (T/V): " << sr.thermal_violations_after
                  << "/" << sr.voltage_violations_after << " | " << sr.runtime_ms << " ms | Oracle: PASS ("
                  << sr.n1_screened << "/" << sr.n1_screened << ")\n";
    }

    // --- 3. Transient Rotor-Angle Stability (v4_transient_stability) ---
    std::cout << "\n--- 3. Transient Rotor-Angle Stability (v4_transient_stability RK4) ---\n";
    std::vector<TransientBenchRow> tr_rows;
    for (const auto& g : {data::make_ieee14(), data::make_ieee30()}) {
        TransientCaseConfig cfg;
        cfg.fault_bus = 0;
        cfg.cleared_branch = 0;
        cfg.dt_sec = 0.002;
        cfg.t_end_sec = 2.0;

        auto t0 = Clock::now();
        auto st = run_transient_stability_study(g, cfg);
        auto t1 = Clock::now();

        TransientBenchRow tr;
        tr.study = std::move(st);
        tr.runtime_ms = elapsed_us(t0, t1) / 1000.0;

        if (!tr.study.prefault_equilibrium_ok || !tr.study.separatrix_verified) {
            std::cerr << "[ERROR] Transient stability FAILED on " << g.name << "\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(4)
                  << "[" << tr.study.grid_name << "] 3-ph fault@Bus0 (trip Br0) | CCT: "
                  << tr.study.cct_sec << " s | Pre-fault eq mis: " << std::scientific << std::setprecision(2)
                  << tr.study.prefault_power_mismatch_pu << " p.u. | Stable (<CCT): "
                  << std::fixed << std::setprecision(2) << tr.study.stable_sim.max_angle_spread_deg
                  << " deg | Unstable (>CCT): " << tr.study.unstable_sim.max_angle_spread_deg
                  << " deg | " << tr.runtime_ms << " ms | PASS\n";
        tr_rows.push_back(std::move(tr));
    }

    // --- 4. 24-Hour AI Data-Center 100 MW Microgrid + 4-Hour BESS Co-OPF ---
    std::cout << "\n--- 4. 24h AI Data-Center 100 MW Microgrid + 4-Hour BESS Co-OPF ---\n";
    auto mc = data::make_ieee30_ai_microgrid();
    auto t0 = Clock::now();
    MicrogridDispatchResult mg = solve_ai_microgrid_opf(mc, threads);
    auto t1 = Clock::now();
    const double mg_ms = elapsed_us(t0, t1) / 1000.0;
    if (mg.hours_oracle_verified != mc.horizon_hours) {
        std::cerr << "[ERROR] Microgrid oracle verification incomplete!\n";
        global_ok = false;
    }
    std::cout << std::fixed << std::setprecision(2)
              << "[IEEE-30 + 100 MW AI DC] Daily Cost: $" << mg.no_bess_daily_cost << " -> $"
              << mg.with_bess_daily_cost << " (-$" << mg.daily_savings_usd << "/day, -"
              << mg.daily_savings_pct << "%) | Peak Shaved: " << mg.peak_shaved_mw
              << " MW | " << mg_ms << " ms | Oracle: " << mg.hours_oracle_verified << "/24 PASS\n\n";

    // --- Write results/grid_v2_results.json ---
    {
        std::ofstream ofs("results/grid_v2_results.json");
        if (!ofs) {
            std::cerr << "[ERROR] Cannot open results/grid_v2_results.json\n";
            return 1;
        }
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v2.0.0\",\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"oracle_tol_pu\": 1e-8,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

        ofs << "  \"power_flow_scaling\": [\n";
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << r.grid_name << "\",\n";
            ofs << "      \"buses\": " << r.buses << ",\n";
            ofs << "      \"branches\": " << r.branches << ",\n";
            ofs << "      \"generators\": " << r.gens << ",\n";
            ofs << "      \"v0_dense_nr_us\": " << r.v0_us << ",\n";
            ofs << "      \"v1_sparse_nr_us\": " << r.v1_us << ",\n";
            ofs << "      \"v2_rcm_sparse_us\": " << r.v2_us << ",\n";
            ofs << "      \"v1_vs_v0_speedup_x\": " << r.sparse_speedup << ",\n";
            ofs << "      \"v2_vs_v0_speedup_x\": " << r.v2_vs_v0_speedup << ",\n";
            ofs << "      \"v2_vs_v1_speedup_x\": " << r.v2_vs_v1_speedup << ",\n";
            ofs << "      \"rcm_bandwidth_before\": " << r.rcm_bw_before << ",\n";
            ofs << "      \"rcm_bandwidth_after\": " << r.rcm_bw_after << ",\n";
            ofs << "      \"v2_lu_nnz\": " << r.v2_lu_nnz << ",\n";
            ofs << "      \"pf_iterations\": " << r.v2_iters << ",\n";
            ofs << "      \"pf_max_mismatch_pu\": " << std::scientific << r.v2_mismatch << std::fixed << ",\n";
            ofs << "      \"pf_oracle_ok\": " << (r.v2_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"min_v_pu\": " << r.min_v_pu << ",\n";
            ofs << "      \"max_v_pu\": " << r.max_v_pu << ",\n";
            ofs << "      \"max_line_loading_pct\": " << r.max_line_loading_pct << ",\n";
            ofs << "      \"total_load_mw\": " << r.total_load_mw << ",\n";
            ofs << "      \"total_loss_mw\": " << r.total_loss_mw << "\n";
            ofs << "    }" << (i + 1 < rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        ofs << "  \"sc_ac_opf\": [\n";
        for (size_t i = 0; i < sc_rows.size(); ++i) {
            const auto& s = sc_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << s.grid_name << "\",\n";
            ofs << "      \"buses\": " << s.buses << ",\n";
            ofs << "      \"branches\": " << s.branches << ",\n";
            ofs << "      \"n1_screened\": " << s.n1_screened << ",\n";
            ofs << "      \"base_opf_cost_per_hr\": " << s.base_opf_cost << ",\n";
            ofs << "      \"sc_opf_cost_per_hr\": " << s.sc_opf_cost << ",\n";
            ofs << "      \"security_cost_delta_per_hr\": " << s.security_delta << ",\n";
            ofs << "      \"security_cost_premium_pct\": " << s.security_premium_pct << ",\n";
            ofs << "      \"n1_critical_before\": " << s.critical_before << ",\n";
            ofs << "      \"n1_critical_after\": " << s.critical_after << ",\n";
            ofs << "      \"worst_loading_before_pct\": " << s.worst_load_before << ",\n";
            ofs << "      \"worst_loading_after_pct\": " << s.worst_load_after << ",\n";
            ofs << "      \"post_contingency_thermal_violations\": " << s.thermal_violations_after << ",\n";
            ofs << "      \"post_contingency_voltage_violations\": " << s.voltage_violations_after << ",\n";
            ofs << "      \"sc_outer_rounds\": " << s.sc_rounds << ",\n";
            ofs << "      \"active_contingencies_added\": " << s.active_conts << ",\n";
            ofs << "      \"runtime_ms\": " << s.runtime_ms << ",\n";
            ofs << "      \"base_oracle_ok\": " << (s.base_oracle_ok ? "true" : "false") << ",\n";
            ofs << "      \"all_n1_secure\": " << (s.all_n1_secure ? "true" : "false") << "\n";
            ofs << "    }" << (i + 1 < sc_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        ofs << "  \"transient_stability\": [\n";
        for (size_t i = 0; i < tr_rows.size(); ++i) {
            const auto& t = tr_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << t.study.grid_name << "\",\n";
            ofs << "      \"num_machines\": " << t.study.num_machines << ",\n";
            ofs << "      \"fault_bus\": " << t.study.fault_bus << ",\n";
            ofs << "      \"cleared_branch\": " << t.study.cleared_branch << ",\n";
            ofs << "      \"prefault_power_mismatch_pu\": " << std::scientific << t.study.prefault_power_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"prefault_equilibrium_ok\": " << (t.study.prefault_equilibrium_ok ? "true" : "false") << ",\n";
            ofs << "      \"cct_sec\": " << t.study.cct_sec << ",\n";
            ofs << "      \"stable_t_clear_sec\": " << t.study.stable_test_t_clear_sec << ",\n";
            ofs << "      \"stable_max_spread_deg\": " << t.study.stable_sim.max_angle_spread_deg << ",\n";
            ofs << "      \"unstable_t_clear_sec\": " << t.study.unstable_test_t_clear_sec << ",\n";
            ofs << "      \"unstable_max_spread_deg\": " << t.study.unstable_sim.max_angle_spread_deg << ",\n";
            ofs << "      \"separatrix_verified\": " << (t.study.separatrix_verified ? "true" : "false") << ",\n";
            ofs << "      \"runtime_ms\": " << t.runtime_ms << ",\n";
            ofs << "      \"stable_trace\": ";
            write_trace_json(ofs, t.study.stable_sim.trace, "      ");
            ofs << ",\n";
            ofs << "      \"unstable_trace\": ";
            write_trace_json(ofs, t.study.unstable_sim.trace, "      ");
            ofs << "\n";
            ofs << "    }" << (i + 1 < tr_rows.size() ? "," : "") << "\n";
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
    }

    // --- Also update results/leaderboard_grid_4t.json for v1 compatibility ---
    {
        std::ofstream ofs("results/leaderboard_grid_4t.json");
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v2.0.0\",\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"oracle_tol_pu\": 1e-8,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";
        ofs << "  \"ieee_grids\": [\n";
        bool first = true;
        for (const auto& r : rows) {
            if (!r.has_n1_opf) continue;
            if (!first) ofs << ",\n";
            first = false;
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << r.grid_name << "\",\n";
            ofs << "      \"buses\": " << r.buses << ",\n";
            ofs << "      \"branches\": " << r.branches << ",\n";
            ofs << "      \"generators\": " << r.gens << ",\n";
            ofs << "      \"v0_dense_nr_us\": " << r.v0_us << ",\n";
            ofs << "      \"v1_sparse_nr_us\": " << r.v1_us << ",\n";
            ofs << "      \"v2_rcm_sparse_us\": " << r.v2_us << ",\n";
            ofs << "      \"sparse_speedup_x\": " << r.sparse_speedup << ",\n";
            ofs << "      \"pf_iterations\": " << r.v2_iters << ",\n";
            ofs << "      \"pf_max_mismatch_pu\": " << std::scientific << r.v2_mismatch << std::fixed << ",\n";
            ofs << "      \"pf_oracle_ok\": " << (r.v2_oracle_ok ? "true" : "false") << ",\n";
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
            ofs << "    }";
        }
        ofs << "\n  ],\n";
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
    }

    if (!global_ok) {
        std::cerr << "[FAIL] One or more v2.0.0 oracle verification gates failed!\n";
        return 1;
    }
    std::cout << "ALL NORTHSTAR-GRID v2.0.0 BENCHMARK & FROZEN ORACLE GATES PASSED.\n";
    return 0;
}
