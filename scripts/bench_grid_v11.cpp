// ============================================================================
// NorthStar-Grid v11.0.0 — Continuation Power Flow & VAR Margin Uplift (v21) &
//                          Multi-Area Interconnected Tie-Line AGC (v22)
//                          4-Core AVX2+OpenMP Benchmark Suite
// Writes results/grid_v11_benchmarks.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../oracle/grid_v11_oracle.hpp"
#include "../solvers/v21_voltage_collapse_cpf.hpp"
#include "../solvers/v22_multiarea_agc.hpp"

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
    std::cout << " NorthStar-Grid v11.0.0 — CPF+VAR Uplift (v21) & Multi-Area AGC (v22)\n";
    std::cout << " OpenMP Threads: " << threads
              << " | Frozen Oracle v11 (AC<1e-11, Uplift>=15%, RK4<1e-9, BAL-001)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. v21: Continuation Power Flow & Optimal Shunt VAR Margin Uplift
    // ------------------------------------------------------------------------
    std::cout << "--- 1. Continuation Power Flow & Shunt VAR Margin Uplift (v21) ---\n";
    const auto p14 = make_ieee14_voltage_collapse_problem();
    const auto s14 = solve_v21_voltage_collapse_var(p14);
    const auto r14 = oracle_v11::verify_voltage_collapse_var(p14, s14);

    const auto p30 = make_ieee30_voltage_collapse_problem();
    const auto s30 = solve_v21_voltage_collapse_var(p30);
    const auto r30 = oracle_v11::verify_voltage_collapse_var(p30, s30);

    auto print_cpf = [](const VoltageCollapseProblemV11& p,
                        const VoltageCollapseSolutionV11& s,
                        const VoltageCollapseOracleReportV11& r) {
        std::cout << std::fixed << std::setprecision(4)
                  << "[" << p.name << "] lam_max "
                  << r.base_report.lambda_max_verified << " -> " << r.comp_report.lambda_max_verified
                  << " | Margin " << std::setprecision(2)
                  << r.base_report.margin_mw_verified << " -> " << r.comp_report.margin_mw_verified
                  << " MW (+" << r.verified_margin_uplift_pct << "% with "
                  << r.verified_total_var_mvar << " MVAr) | WeakBus="
                  << r.base_report.weakest_bus_verified << " (V=" << std::setprecision(4)
                  << r.base_report.weakest_v_pu_verified << ") | sig_min "
                  << std::scientific << std::setprecision(2)
                  << r.base_report.sigma_min_base_verified << "->" << r.base_report.sigma_min_nose_verified
                  << " (ratio " << std::fixed << std::setprecision(3) << r.base_report.sigma_min_ratio
                  << ", det_ratio " << std::scientific << std::setprecision(2) << r.base_report.det_ratio_verified
                  << ") | AC_mis=" << std::max(r.base_report.max_mismatch_pu, r.comp_report.max_mismatch_pu)
                  << " | " << std::fixed << std::setprecision(2) << s.runtime_ms
                  << " ms | Oracle v11: " << (r.all_ok ? "PASS" : "FAIL") << "\n";
    };
    print_cpf(p14, s14, r14);
    print_cpf(p30, s30, r30);

    if (!r14.all_ok || r14.verified_margin_uplift_pct < 15.0) {
        std::cerr << "[ERROR] v21 IEEE-14 CPF+VAR FAILED frozen v11 oracle! "
                  << "(var=" << r14.var_budget_ok << " ov=" << r14.base_overvoltage_ok
                  << " base=" << r14.base_curve_ok << " comp=" << r14.comp_curve_ok
                  << " up=" << r14.uplift_ok << ")\n";
        global_ok = false;
    }
    if (!r30.all_ok || r30.verified_margin_uplift_pct < 15.0) {
        std::cerr << "[ERROR] v21 IEEE-30 CPF+VAR FAILED frozen v11 oracle! "
                  << "(var=" << r30.var_budget_ok << " ov=" << r30.base_overvoltage_ok
                  << " base=" << r30.base_curve_ok << " comp=" << r30.comp_curve_ok
                  << " up=" << r30.uplift_ok << ")\n";
        global_ok = false;
    }

    const auto cpf_sw = benchmark_v21_cpf_sweep(64, threads);
    std::cout << std::fixed << std::setprecision(2)
              << "[v21 64-Scenario IEEE-30 CPF Sweep] " << cpf_sw.serial_ms << " -> " << cpf_sw.omp_ms
              << " ms (" << cpf_sw.speedup_x << "x) | passed="
              << cpf_sw.scenarios_oracle_passed << "/" << cpf_sw.num_scenarios
              << " | lam=" << std::setprecision(4) << cpf_sw.min_lambda_max << ".." << cpf_sw.max_lambda_max
              << " | diff=" << std::scientific << std::setprecision(2) << cpf_sw.max_lambda_diff << "\n";
    if (cpf_sw.scenarios_oracle_passed != cpf_sw.num_scenarios ||
        cpf_sw.max_lambda_diff >= 1e-12 ||
        cpf_sw.speedup_x < 1.5) {
        std::cerr << "[ERROR] v21 64-scenario CPF sweep FAILED parity/oracle/speedup ("
                  << cpf_sw.speedup_x << "x)!\n";
        global_ok = false;
    }

    // ------------------------------------------------------------------------
    // 2. v22: Multi-Area Interconnected Tie-Line AGC + Governor Restoration
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. Multi-Area Interconnected Tie-Line AGC Restoration (v22) ---\n";
    const auto agc2 = solve_v22_agc_comparison(2, 100.0);
    const auto r_agc2 = oracle_v11::verify_multiarea_agc_comparison(
        agc2.sys_droop, agc2.traj_droop, agc2.sys_agc, agc2.traj_agc);

    const auto agc3 = solve_v22_agc_comparison(3, 100.0);
    const auto r_agc3 = oracle_v11::verify_multiarea_agc_comparison(
        agc3.sys_droop, agc3.traj_droop, agc3.sys_agc, agc3.traj_agc);

    auto print_agc = [](const std::string& label,
                        const MultiAreaAgcComparisonResultV22& s,
                        const MultiAreaAgcComparisonReportV11& r) {
        std::cout << std::fixed << std::setprecision(4)
                  << "[" << label << "] Droop: nadir=" << r.droop_report.verified_min_nadir_hz
                  << " Hz, ss|df|=" << r.droop_report.verified_max_abs_ss_freq_err_hz
                  << " Hz, ss|tie|=" << std::setprecision(2) << r.droop_report.verified_max_abs_ss_tie_mw
                  << " MW | AGC: nadir=" << std::setprecision(4) << r.agc_report.verified_min_nadir_hz
                  << " Hz, ss|df|=" << std::scientific << std::setprecision(2)
                  << r.agc_report.verified_max_abs_ss_freq_err_hz
                  << " Hz, ss|ACE|=" << r.agc_report.verified_max_abs_ss_ace_pu
                  << ", rk4_err=" << std::max(r.droop_report.max_traj_err, r.agc_report.max_traj_err)
                  << " | " << std::fixed << std::setprecision(2) << s.runtime_ms
                  << " ms | Oracle v11: " << (r.all_ok ? "PASS" : "FAIL") << "\n";
    };
    print_agc("2-Area-100MW-AI-Campus", agc2, r_agc2);
    print_agc("3-Area-100MW-AI-Campus", agc3, r_agc3);

    if (!r_agc2.all_ok || !r_agc3.all_ok) {
        std::cerr << "[ERROR] v22 Multi-Area AGC FAILED frozen v11 oracle!\n";
        global_ok = false;
    }

    const auto agc_sw = benchmark_v22_agc_sweep(64, threads);
    std::cout << std::fixed << std::setprecision(2)
              << "[v22 64-Disturbance 3-Area AGC Sweep] " << agc_sw.serial_ms << " -> " << agc_sw.omp_ms
              << " ms (" << agc_sw.speedup_x << "x) | passed="
              << agc_sw.disturbances_oracle_passed << "/" << agc_sw.num_disturbances
              << " | min_nadir=" << std::setprecision(4) << agc_sw.min_nadir_hz
              << " Hz | max_ss_df=" << std::scientific << std::setprecision(2) << agc_sw.max_ss_freq_err_hz
              << " Hz | diff=" << agc_sw.max_nadir_diff_hz << " Hz\n";
    if (agc_sw.disturbances_oracle_passed != agc_sw.num_disturbances ||
        agc_sw.max_nadir_diff_hz >= 1e-12 ||
        agc_sw.speedup_x < 1.5) {
        std::cerr << "[ERROR] v22 64-disturbance AGC sweep FAILED parity/oracle/speedup ("
                  << agc_sw.speedup_x << "x)!\n";
        global_ok = false;
    }

    // ------------------------------------------------------------------------
    // Emit results/grid_v11_benchmarks.json
    // ------------------------------------------------------------------------
    std::ofstream jf("results/grid_v11_benchmarks.json");
    jf << std::setprecision(12);
    jf << "{\n";
    jf << "  \"engine\": \"NorthStar-Grid v11.0.0\",\n";
    jf << "  \"measured_on_silicon\": true,\n";
    jf << "  \"gpu_measured\": false,\n";
    jf << "  \"omp_threads\": " << threads << ",\n";
    jf << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

    // v21 CPF + VAR arrays (including sampled P-V nose curve points for dashboard SVG)
    auto write_cpf_entry = [&](const VoltageCollapseProblemV11& p,
                               const VoltageCollapseSolutionV11& s,
                               const VoltageCollapseOracleReportV11& r,
                               bool comma) {
        const int wb = r.base_report.weakest_bus_verified;
        jf << "    {\n";
        jf << "      \"grid\": \"" << p.name << "\",\n";
        jf << "      \"buses\": " << p.grid.buses.size() << ",\n";
        jf << "      \"oracle_ok\": " << (r.all_ok ? "true" : "false") << ",\n";
        jf << "      \"base_lambda_max\": " << r.base_report.lambda_max_verified << ",\n";
        jf << "      \"comp_lambda_max\": " << r.comp_report.lambda_max_verified << ",\n";
        jf << "      \"base_load_mw\": " << r.base_report.base_load_mw_verified << ",\n";
        jf << "      \"base_margin_mw\": " << r.base_report.margin_mw_verified << ",\n";
        jf << "      \"comp_margin_mw\": " << r.comp_report.margin_mw_verified << ",\n";
        jf << "      \"margin_uplift_pct\": " << r.verified_margin_uplift_pct << ",\n";
        jf << "      \"total_var_mvar\": " << r.verified_total_var_mvar << ",\n";
        jf << "      \"max_comp_base_v_pu\": " << r.max_comp_base_v_pu << ",\n";
        jf << "      \"weakest_bus\": " << wb << ",\n";
        jf << "      \"weakest_v_base_nose_pu\": " << r.base_report.weakest_v_pu_verified << ",\n";
        jf << "      \"weakest_v_comp_nose_pu\": " << r.comp_report.weakest_v_pu_verified << ",\n";
        jf << "      \"sigma_min_base\": " << r.base_report.sigma_min_base_verified << ",\n";
        jf << "      \"sigma_min_nose\": " << r.base_report.sigma_min_nose_verified << ",\n";
        jf << "      \"sigma_min_ratio\": " << r.base_report.sigma_min_ratio << ",\n";
        jf << "      \"det_ratio_nose_over_base\": " << r.base_report.det_ratio_verified << ",\n";
        jf << "      \"max_kirchhoff_mismatch_pu\": "
           << std::max(r.base_report.max_mismatch_pu, r.comp_report.max_mismatch_pu) << ",\n";
        jf << "      \"base_num_points\": " << r.base_report.num_points << ",\n";
        jf << "      \"comp_num_points\": " << r.comp_report.num_points << ",\n";
        jf << "      \"runtime_ms\": " << s.runtime_ms << ",\n";
        jf << "      \"var_allocations\": [";
        for (size_t i = 0; i < s.var_allocations.size(); ++i) {
            jf << "{\"bus\": " << s.var_allocations[i].bus_id
               << ", \"q_mvar\": " << s.var_allocations[i].q_mvar << "}";
            if (i + 1 < s.var_allocations.size()) jf << ", ";
        }
        jf << "],\n";
        // Sampled base & comp P-V curve at weakest bus for dashboard plot
        auto emit_pv = [&](const CpfCurveSolutionV11& curve) {
            jf << "[";
            const size_t np = curve.points.size();
            const size_t stride = std::max<size_t>(1, np / 24);
            bool first = true;
            for (size_t k = 0; k < np; k += stride) {
                if (!first) jf << ", ";
                first = false;
                jf << "[" << curve.points[k].lambda << ", " << curve.points[k].V[wb] << "]";
            }
            if ((np - 1) % stride != 0) {
                jf << ", [" << curve.points.back().lambda << ", " << curve.points.back().V[wb] << "]";
            }
            jf << "]";
        };
        jf << "      \"base_pv_curve\": "; emit_pv(s.base_curve); jf << ",\n";
        jf << "      \"comp_pv_curve\": "; emit_pv(s.comp_curve); jf << "\n";
        jf << "    }" << (comma ? "," : "") << "\n";
    };

    jf << "  \"voltage_collapse_cpf_v21\": [\n";
    write_cpf_entry(p14, s14, r14, true);
    write_cpf_entry(p30, s30, r30, false);
    jf << "  ],\n";

    jf << "  \"cpf_sweep_v21\": {\n";
    jf << "    \"num_scenarios\": " << cpf_sw.num_scenarios << ",\n";
    jf << "    \"scenarios_oracle_passed\": " << cpf_sw.scenarios_oracle_passed << ",\n";
    jf << "    \"serial_ms\": " << cpf_sw.serial_ms << ",\n";
    jf << "    \"omp_ms\": " << cpf_sw.omp_ms << ",\n";
    jf << "    \"speedup_x\": " << cpf_sw.speedup_x << ",\n";
    jf << "    \"max_lambda_diff\": " << cpf_sw.max_lambda_diff << ",\n";
    jf << "    \"min_lambda_max\": " << cpf_sw.min_lambda_max << ",\n";
    jf << "    \"max_lambda_max\": " << cpf_sw.max_lambda_max << "\n";
    jf << "  },\n";

    // v22 Multi-Area AGC entries (with downsampled trajectories for dashboard SVG)
    auto write_agc_entry = [&](const std::string& label,
                               const MultiAreaAgcComparisonResultV22& s,
                               const MultiAreaAgcComparisonReportV11& r,
                               bool comma) {
        jf << "    {\n";
        jf << "      \"system\": \"" << label << "\",\n";
        jf << "      \"num_areas\": " << s.sys_agc.areas.size() << ",\n";
        jf << "      \"load_step_mw\": 100.0,\n";
        jf << "      \"oracle_ok\": " << (r.all_ok ? "true" : "false") << ",\n";
        jf << "      \"droop_nadir_hz\": " << r.droop_report.verified_min_nadir_hz << ",\n";
        jf << "      \"droop_ss_freq_err_hz\": " << r.droop_report.verified_max_abs_ss_freq_err_hz << ",\n";
        jf << "      \"droop_ss_tie_mw\": " << r.droop_report.verified_max_abs_ss_tie_mw << ",\n";
        jf << "      \"agc_nadir_hz\": " << r.agc_report.verified_min_nadir_hz << ",\n";
        jf << "      \"agc_ss_freq_err_hz\": " << r.agc_report.verified_max_abs_ss_freq_err_hz << ",\n";
        jf << "      \"agc_ss_ace_pu\": " << r.agc_report.verified_max_abs_ss_ace_pu << ",\n";
        jf << "      \"agc_ss_tie_mw\": " << r.agc_report.verified_max_abs_ss_tie_mw << ",\n";
        jf << "      \"max_traj_err\": " << std::max(r.droop_report.max_traj_err, r.agc_report.max_traj_err) << ",\n";
        jf << "      \"nerc_bal001_nadir_ok\": " << (r.agc_report.nadir_nerc_ok ? "true" : "false") << ",\n";
        jf << "      \"runtime_ms\": " << s.runtime_ms << ",\n";
        // Downsampled Area 0 frequency & tie-flow trajectories (every 1.0 s = every 20 samples)
        const size_t m = s.traj_agc.t_s.size();
        jf << "      \"t_s\": [";
        for (size_t k = 0; k < m; k += 20) {
            if (k > 0) jf << ", ";
            jf << s.traj_agc.t_s[k];
        }
        jf << "],\n";
        jf << "      \"droop_f0_hz\": [";
        for (size_t k = 0; k < m; k += 20) {
            if (k > 0) jf << ", ";
            jf << s.traj_droop.freq_hz[0][k];
        }
        jf << "],\n";
        jf << "      \"agc_f0_hz\": [";
        for (size_t k = 0; k < m; k += 20) {
            if (k > 0) jf << ", ";
            jf << s.traj_agc.freq_hz[0][k];
        }
        jf << "],\n";
        jf << "      \"agc_tie0_mw\": [";
        for (size_t k = 0; k < m; k += 20) {
            if (k > 0) jf << ", ";
            jf << s.traj_agc.tie_flow_mw[0][k];
        }
        jf << "]\n";
        jf << "    }" << (comma ? "," : "") << "\n";
    };

    jf << "  \"multiarea_agc_v22\": [\n";
    write_agc_entry("2-Area-100MW-AI-Campus", agc2, r_agc2, true);
    write_agc_entry("3-Area-100MW-AI-Campus", agc3, r_agc3, false);
    jf << "  ],\n";

    jf << "  \"agc_sweep_v22\": {\n";
    jf << "    \"num_disturbances\": " << agc_sw.num_disturbances << ",\n";
    jf << "    \"disturbances_oracle_passed\": " << agc_sw.disturbances_oracle_passed << ",\n";
    jf << "    \"serial_ms\": " << agc_sw.serial_ms << ",\n";
    jf << "    \"omp_ms\": " << agc_sw.omp_ms << ",\n";
    jf << "    \"speedup_x\": " << agc_sw.speedup_x << ",\n";
    jf << "    \"max_nadir_diff_hz\": " << agc_sw.max_nadir_diff_hz << ",\n";
    jf << "    \"min_nadir_hz\": " << agc_sw.min_nadir_hz << ",\n";
    jf << "    \"max_ss_freq_err_hz\": " << agc_sw.max_ss_freq_err_hz << "\n";
    jf << "  }\n";
    jf << "}\n";
    jf.close();

    std::cout << "\n[Wrote] results/grid_v11_benchmarks.json | Overall: "
              << (global_ok ? "ALL ORACLE GATES PASSED" : "FAILED") << "\n";
    return global_ok ? 0 : 1;
}
