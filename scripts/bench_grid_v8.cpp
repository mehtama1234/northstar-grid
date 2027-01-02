// ============================================================================
// NorthStar-Grid v8.0.0 — AI DC Microgrid & BESS Co-Optimizer (v15) &
//                         GFM-VSM Inverter Frequency-Stability (v16)
//                         4-Core AVX2+OpenMP Benchmark Suite
// Writes results/grid_v8_benchmarks.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../oracle/grid_v8_oracle.hpp"
#include "../solvers/v15_microgrid_bess.hpp"
#include "../solvers/v16_gfm_vsm_stability.hpp"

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
    std::cout << " NorthStar-Grid v8.0.0 — AI-DC Microgrid+BESS (v15) & GFM-VSM (v16)\n";
    std::cout << " OpenMP Threads: " << threads
              << " | Frozen Oracle v8 (PB<1e-11 MW, SoC<1e-11 MWh, ODE<1e-9 Hz)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. v15: 24-Hour AI Data-Center Microgrid & BESS Peak-Shaving Co-Optimizer
    // ------------------------------------------------------------------------
    std::cout << "--- 1. AI Data-Center Microgrid & BESS Co-Optimizer (v15) ---\n";
    const auto prob = make_ai_dc_100mw_microgrid();
    const auto sol = solve_v15_microgrid_bess(prob);
    const auto mg_rep = oracle_v8::verify_microgrid_bess(prob, sol);
    if (!mg_rep.all_ok ||
        mg_rep.max_power_balance_err_mw >= 1e-11 ||
        mg_rep.max_soc_err_mwh >= 1e-11 ||
        mg_rep.cost_savings_pct < 15.0 ||
        mg_rep.peak_reduction_pct < 20.0) {
        std::cerr << "[ERROR] v15 Microgrid+BESS FAILED frozen v8 oracle!\n";
        global_ok = false;
    }

    const auto mg_sweep = benchmark_v15_scenario_sweep(prob, 64, threads);
    if (mg_sweep.scenarios_oracle_passed != mg_sweep.num_scenarios ||
        mg_sweep.max_cost_diff_usd >= 1e-9) {
        std::cerr << "[ERROR] v15 64-scenario sweep FAILED parity or oracle!\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(2)
              << "[" << prob.name << "] Naive $" << mg_rep.naive_total_cost_usd
              << " (peak " << mg_rep.naive_peak_grid_mw << " MW) -> Opt $"
              << mg_rep.verified_total_cost_usd << " (peak " << mg_rep.verified_peak_grid_mw
              << " MW) | cost -" << mg_rep.cost_savings_pct << "%, peak -"
              << mg_rep.peak_reduction_pct << "% | pb_err="
              << std::scientific << mg_rep.max_power_balance_err_mw
              << " MW | soc_err=" << mg_rep.max_soc_err_mwh
              << " MWh | " << std::fixed << std::setprecision(2) << sol.runtime_ms
              << " ms | Oracle v8: " << (mg_rep.all_ok ? "PASS" : "FAIL") << "\n";
    std::cout << std::fixed << std::setprecision(2)
              << "[v15 64-Scenario Sweep] " << mg_sweep.serial_ms << " -> " << mg_sweep.omp_ms
              << " ms (" << mg_sweep.speedup_x << "x) | passed="
              << mg_sweep.scenarios_oracle_passed << "/" << mg_sweep.num_scenarios
              << " | savings=" << mg_sweep.min_savings_pct << "%.." << mg_sweep.max_savings_pct
              << "% | diff=$" << std::scientific << mg_sweep.max_cost_diff_usd << "\n";

    // ------------------------------------------------------------------------
    // 2. v16: GFM-VSM vs GFL Inverter Frequency-Stability Solver
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. Grid-Forming VSM vs GFL Frequency-Stability Solver (v16) ---\n";
    const auto study = run_v16_gfm_vs_gfl_study();
    const auto& comp = study.oracle_report;
    if (!comp.all_ok ||
        !comp.gfl_violates_nadir ||
        !comp.gfm_meets_grid_code ||
        comp.gfl_report.max_f_err_hz >= 1e-9 ||
        comp.gfm_report.max_f_err_hz >= 1e-9 ||
        comp.gfm_report.verified_f_nadir_hz < 59.55 ||
        comp.gfm_report.verified_max_abs_rocof_hz_s > 1.0) {
        std::cerr << "[ERROR] v16 GFM-VSM vs GFL FAILED frozen v8 oracle!\n";
        global_ok = false;
    }

    const auto sm = benchmark_v16_stability_map_sweep(threads);
    if (sm.num_points != 64 || sm.max_nadir_diff_hz >= 1e-12 ||
        sm.grid_code_pass_count <= 0 || sm.grid_code_pass_count >= 64) {
        std::cerr << "[ERROR] v16 64-point (Hv, Dv) stability map FAILED!\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(4)
              << "[GFL  Low-Inertia Heff=1.2s] nadir=" << comp.gfl_report.verified_f_nadir_hz
              << " Hz (t=" << comp.gfl_report.verified_t_nadir_s << "s) | max|RoCoF|="
              << comp.gfl_report.verified_max_abs_rocof_hz_s << " Hz/s | f_final="
              << comp.gfl_report.verified_f_final_hz << " Hz | err="
              << std::scientific << std::setprecision(2) << comp.gfl_report.max_f_err_hz
              << " Hz | COLLAPSE (<59.2 Hz): " << (comp.gfl_violates_nadir ? "VERIFIED" : "FAIL") << "\n";
    std::cout << std::fixed << std::setprecision(4)
              << "[GFM-VSM Hv=5.0s, Dv=25.0]  nadir=" << comp.gfm_report.verified_f_nadir_hz
              << " Hz (t=" << comp.gfm_report.verified_t_nadir_s << "s) | max|RoCoF|="
              << comp.gfm_report.verified_max_abs_rocof_hz_s << " Hz/s | f_final="
              << comp.gfm_report.verified_f_final_hz << " Hz | err="
              << std::scientific << std::setprecision(2) << comp.gfm_report.max_f_err_hz
              << " Hz | Oracle v8: " << (comp.all_ok ? "PASS" : "FAIL") << "\n";
    std::cout << std::fixed << std::setprecision(2)
              << "[v16 64-Point (Hv,Dv) Map]  " << sm.serial_ms << " -> " << sm.omp_ms
              << " ms (" << sm.speedup_x << "x) | grid_code_pass="
              << sm.grid_code_pass_count << "/" << sm.num_points
              << " | diff=" << std::scientific << sm.max_nadir_diff_hz << " Hz\n";

    // ------------------------------------------------------------------------
    // Emit results/grid_v8_benchmarks.json
    // ------------------------------------------------------------------------
    std::ofstream jf("results/grid_v8_benchmarks.json");
    jf << std::setprecision(12);
    jf << "{\n";
    jf << "  \"engine\": \"NorthStar-Grid v8.0.0\",\n";
    jf << "  \"measured_on_silicon\": true,\n";
    jf << "  \"gpu_measured\": false,\n";
    jf << "  \"omp_threads\": " << threads << ",\n";
    jf << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

    // v15 section
    jf << "  \"microgrid_bess_v15\": {\n";
    jf << "    \"system\": \"" << prob.name << "\",\n";
    jf << "    \"horizon_hours\": " << prob.horizon_hours << ",\n";
    jf << "    \"oracle_ok\": " << (mg_rep.all_ok ? "true" : "false") << ",\n";
    jf << "    \"naive_energy_cost_usd\": " << mg_rep.naive_energy_cost_usd << ",\n";
    jf << "    \"naive_demand_cost_usd\": " << mg_rep.naive_demand_cost_usd << ",\n";
    jf << "    \"naive_total_cost_usd\": " << mg_rep.naive_total_cost_usd << ",\n";
    jf << "    \"naive_peak_grid_mw\": " << mg_rep.naive_peak_grid_mw << ",\n";
    jf << "    \"opt_energy_cost_usd\": " << mg_rep.verified_energy_cost_usd << ",\n";
    jf << "    \"opt_demand_cost_usd\": " << mg_rep.verified_demand_cost_usd << ",\n";
    jf << "    \"opt_total_cost_usd\": " << mg_rep.verified_total_cost_usd << ",\n";
    jf << "    \"opt_peak_grid_mw\": " << mg_rep.verified_peak_grid_mw << ",\n";
    jf << "    \"cost_savings_pct\": " << mg_rep.cost_savings_pct << ",\n";
    jf << "    \"peak_reduction_pct\": " << mg_rep.peak_reduction_pct << ",\n";
    jf << "    \"max_power_balance_err_mw\": " << mg_rep.max_power_balance_err_mw << ",\n";
    jf << "    \"max_soc_err_mwh\": " << mg_rep.max_soc_err_mwh << ",\n";
    jf << "    \"min_soc_mwh\": " << mg_rep.min_soc_mwh << ",\n";
    jf << "    \"max_soc_mwh\": " << mg_rep.max_soc_mwh << ",\n";
    jf << "    \"end_soc_mwh\": " << mg_rep.end_soc_mwh << ",\n";
    jf << "    \"runtime_ms\": " << sol.runtime_ms << ",\n";
    jf << "    \"hourly_dispatch\": [\n";
    for (int t = 0; t < prob.horizon_hours; ++t) {
        jf << "      {\"hour\": " << t
           << ", \"load_mw\": " << prob.P_load_mw[t]
           << ", \"solar_avail_mw\": " << prob.P_solar_avail_mw[t]
           << ", \"solar_used_mw\": " << sol.P_solar_used_mw[t]
           << ", \"gas_mw\": " << sol.P_gas_mw[t]
           << ", \"grid_mw\": " << sol.P_grid_mw[t]
           << ", \"bess_chg_mw\": " << sol.P_chg_mw[t]
           << ", \"bess_dis_mw\": " << sol.P_dis_mw[t]
           << ", \"soc_mwh\": " << sol.E_soc_mwh[t + 1]
           << ", \"tou_usd_mwh\": " << prob.tou_price_usd_mwh[t] << "}"
           << (t + 1 < prob.horizon_hours ? "," : "") << "\n";
    }
    jf << "    ],\n";
    jf << "    \"scenario_sweep\": {\n";
    jf << "      \"num_scenarios\": " << mg_sweep.num_scenarios << ",\n";
    jf << "      \"scenarios_oracle_passed\": " << mg_sweep.scenarios_oracle_passed << ",\n";
    jf << "      \"serial_ms\": " << mg_sweep.serial_ms << ",\n";
    jf << "      \"omp_ms\": " << mg_sweep.omp_ms << ",\n";
    jf << "      \"speedup_x\": " << mg_sweep.speedup_x << ",\n";
    jf << "      \"max_cost_diff_usd\": " << mg_sweep.max_cost_diff_usd << ",\n";
    jf << "      \"min_savings_pct\": " << mg_sweep.min_savings_pct << ",\n";
    jf << "      \"max_savings_pct\": " << mg_sweep.max_savings_pct << ",\n";
    jf << "      \"avg_peak_reduction_pct\": " << mg_sweep.avg_peak_reduction_pct << "\n";
    jf << "    }\n";
    jf << "  },\n";

    // v16 section
    jf << "  \"gfm_vsm_stability_v16\": {\n";
    jf << "    \"oracle_ok\": " << (comp.all_ok ? "true" : "false") << ",\n";
    jf << "    \"gfl_violates_nadir\": " << (comp.gfl_violates_nadir ? "true" : "false") << ",\n";
    jf << "    \"gfm_meets_grid_code\": " << (comp.gfm_meets_grid_code ? "true" : "false") << ",\n";
    jf << "    \"ibr_share_pct\": " << (100.0 * study.sys_gfm.ibr_share) << ",\n";
    jf << "    \"ai_load_mw\": " << study.sys_gfm.ai_load_mw << ",\n";
    jf << "    \"trip_pct\": " << (100.0 * study.sys_gfm.trip_pu) << ",\n";
    jf << "    \"t_trip_s\": " << study.sys_gfm.t_trip_s << ",\n";
    jf << "    \"t_end_s\": " << study.sys_gfm.t_end_s << ",\n";
    jf << "    \"gfl\": {\n";
    jf << "      \"H_eff_s\": " << study.sys_gfl.H_sync_s << ",\n";
    jf << "      \"f_nadir_hz\": " << comp.gfl_report.verified_f_nadir_hz << ",\n";
    jf << "      \"t_nadir_s\": " << comp.gfl_report.verified_t_nadir_s << ",\n";
    jf << "      \"max_abs_rocof_hz_s\": " << comp.gfl_report.verified_max_abs_rocof_hz_s << ",\n";
    jf << "      \"f_final_hz\": " << comp.gfl_report.verified_f_final_hz << ",\n";
    jf << "      \"analytic_f_ss_hz\": " << comp.gfl_report.analytic_f_ss_hz << ",\n";
    jf << "      \"max_f_err_hz\": " << comp.gfl_report.max_f_err_hz << ",\n";
    jf << "      \"runtime_ms\": " << study.traj_gfl.runtime_ms << ",\n";
    jf << "      \"oracle_ok\": " << (comp.gfl_report.all_ok ? "true" : "false") << "\n";
    jf << "    },\n";
    jf << "    \"gfm\": {\n";
    jf << "      \"H_sync_s\": " << study.sys_gfm.H_sync_s << ",\n";
    jf << "      \"H_vsm_s\": " << study.sys_gfm.H_vsm_s << ",\n";
    jf << "      \"D_vsm\": " << study.sys_gfm.D_vsm << ",\n";
    jf << "      \"f_nadir_hz\": " << comp.gfm_report.verified_f_nadir_hz << ",\n";
    jf << "      \"t_nadir_s\": " << comp.gfm_report.verified_t_nadir_s << ",\n";
    jf << "      \"max_abs_rocof_hz_s\": " << comp.gfm_report.verified_max_abs_rocof_hz_s << ",\n";
    jf << "      \"f_final_hz\": " << comp.gfm_report.verified_f_final_hz << ",\n";
    jf << "      \"analytic_f_ss_hz\": " << comp.gfm_report.analytic_f_ss_hz << ",\n";
    jf << "      \"max_f_err_hz\": " << comp.gfm_report.max_f_err_hz << ",\n";
    jf << "      \"runtime_ms\": " << study.traj_gfm.runtime_ms << ",\n";
    jf << "      \"oracle_ok\": " << (comp.gfm_report.all_ok ? "true" : "false") << "\n";
    jf << "    },\n";

    // Downsampled trajectories (every 10 steps = 0.1 s -> 101 points)
    jf << "    \"trajectories\": [\n";
    const int n_pts = static_cast<int>(study.traj_gfm.t_s.size());
    for (int i = 0; i < n_pts; i += 10) {
        jf << "      {\"t_s\": " << study.traj_gfm.t_s[i]
           << ", \"gfl_f_hz\": " << study.traj_gfl.f_coi_hz[i]
           << ", \"gfm_f_hz\": " << study.traj_gfm.f_coi_hz[i]
           << ", \"gfl_rocof\": " << study.traj_gfl.rocof_hz_s[i]
           << ", \"gfm_rocof\": " << study.traj_gfm.rocof_hz_s[i] << "}"
           << (i + 10 < n_pts ? "," : "") << "\n";
    }
    jf << "    ],\n";

    jf << "    \"stability_map_sweep\": {\n";
    jf << "      \"num_points\": " << sm.num_points << ",\n";
    jf << "      \"grid_code_pass_count\": " << sm.grid_code_pass_count << ",\n";
    jf << "      \"serial_ms\": " << sm.serial_ms << ",\n";
    jf << "      \"omp_ms\": " << sm.omp_ms << ",\n";
    jf << "      \"speedup_x\": " << sm.speedup_x << ",\n";
    jf << "      \"max_nadir_diff_hz\": " << sm.max_nadir_diff_hz << ",\n";
    jf << "      \"points\": [\n";
    for (int i = 0; i < sm.num_points; ++i) {
        const auto& pt = sm.points[i];
        jf << "        {\"H_vsm_s\": " << pt.H_vsm_s
           << ", \"D_vsm\": " << pt.D_vsm
           << ", \"f_nadir_hz\": " << pt.f_nadir_hz
           << ", \"max_abs_rocof_hz_s\": " << pt.max_abs_rocof_hz_s
           << ", \"grid_code_pass\": " << (pt.grid_code_pass ? "true" : "false") << "}"
           << (i + 1 < sm.num_points ? "," : "") << "\n";
    }
    jf << "      ]\n";
    jf << "    }\n";
    jf << "  }\n";
    jf << "}\n";
    jf.close();

    std::cout << "\nWrote results/grid_v8_benchmarks.json (all_oracle_gates_passed="
              << (global_ok ? "true" : "false") << ")\n";
    return global_ok ? 0 : 1;
}
