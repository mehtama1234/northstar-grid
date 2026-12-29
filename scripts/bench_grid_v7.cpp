// ============================================================================
// NorthStar-Grid v7.0.0 — Small-Signal Modal Stability / PSS (v13) &
//                         IEEE 738 DLR Thermal-Constrained AC-OPF (v14)
//                         4-Core AVX2+OpenMP Benchmark Suite
// Writes results/grid_v7_benchmarks.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v7_oracle.hpp"
#include "../solvers/v13_modal_stability.hpp"
#include "../solvers/v14_ieee738_dlr_opf.hpp"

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
    std::cout << " NorthStar-Grid v7.0.0 — Modal Stability/PSS (v13) & IEEE 738 DLR (v14)\n";
    std::cout << " OpenMP Threads: " << threads
              << " | Frozen Oracle v7 (Eig<1e-12, Heat<1e-12 W/m, AC<1e-11 p.u.)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. Wide-Area Small-Signal Modal Stability & PSS Damping Optimizer (v13)
    // ------------------------------------------------------------------------
    std::cout << "--- 1. Wide-Area Small-Signal Modal Stability & PSS Optimizer (v13) ---\n";
    std::vector<PSSOptimizationResult> modal_rows;
    for (const auto& model : {make_kundur_2area_4gen(), make_new_england_39bus_10gen()}) {
        PSSOptimizationResult r = optimize_v13_pss_damping(model, threads);
        const auto& rep = r.oracle_report;
        if (!rep.all_ok ||
            rep.before_report.max_right_residual >= 1e-12 ||
            rep.after_report.max_right_residual >= 1e-12 ||
            rep.after_report.max_left_residual >= 1e-12 ||
            rep.after_report.max_participation_sum_err >= 1e-12 ||
            rep.before_report.critical_interarea_damping >= 0.05 ||
            rep.after_report.min_oscillatory_damping < 0.15) {
            std::cerr << "[ERROR] v13 Modal/PSS FAILED frozen v7 oracle on " << model.name << "!\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(4)
                  << "[" << r.system_name << "] " << r.num_machines << "G ("
                  << r.base_states << "->" << r.pss_states << " states)"
                  << " | f_ia=" << rep.before_report.critical_interarea_freq_hz << " Hz"
                  << " | zeta: " << std::setprecision(2)
                  << (100.0 * rep.before_report.critical_interarea_damping) << "% -> "
                  << (100.0 * rep.after_report.min_oscillatory_damping) << "%"
                  << " | K_pss=" << std::setprecision(1) << r.best_K_pss
                  << " | eig_res=" << std::scientific << std::setprecision(2)
                  << std::max(rep.after_report.max_right_residual, rep.after_report.max_left_residual)
                  << " | part_err=" << rep.after_report.max_participation_sum_err
                  << " | eig_speedup=" << std::fixed << std::setprecision(2) << r.eigen_speedup_x << "x"
                  << " (" << r.baseline_eigen_ms << "->" << r.optimized_eigen_ms << " ms)"
                  << " | Oracle v7: " << (rep.all_ok ? "PASS" : "FAIL") << "\n";
        modal_rows.push_back(std::move(r));
    }

    // ------------------------------------------------------------------------
    // 2. IEEE 738 Steady-State, RK4 Transient & AVX2+OpenMP Corridor Sweep
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. IEEE Std 738 Electro-Thermal & AVX2+OpenMP Corridor Sweep (v14) ---\n";
    ConductorParams drake;
    WeatherCondition hot_calm;
    hot_calm.t_ambient_c = 40.0;
    hot_calm.wind_speed_m_s = 0.61;
    hot_calm.wind_angle_rad = 0.5 * oracle_v7::PI;
    hot_calm.solar_irradiance_w_m2 = 1000.0;

    WeatherCondition breezy;
    breezy.t_ambient_c = 22.0;
    breezy.wind_speed_m_s = 3.0;
    breezy.wind_angle_rad = 0.5 * oracle_v7::PI;
    breezy.solar_irradiance_w_m2 = 500.0;

    const auto ss_stat_75 = solve_v14_dlr_steady_ampacity(drake, hot_calm, 75.0);
    const auto ss_dlr_75  = solve_v14_dlr_steady_ampacity(drake, breezy, 75.0);
    const auto ss_dlr_100 = solve_v14_dlr_steady_ampacity(drake, breezy, 100.0);
    const auto ss_nr_75   = solve_v14_dlr_steady_temp_nr(drake, breezy, ss_dlr_75.ampacity_a);
    const auto ss_rep     = oracle_v7::verify_dlr_steady_state(drake, breezy, ss_nr_75);
    if (!ss_rep.all_ok || ss_rep.heat_balance_residual_w_m >= 1e-12) {
        std::cerr << "[ERROR] v14 IEEE 738 steady-state FAILED frozen v7 oracle!\n";
        global_ok = false;
    }

    const auto tr_rk4 = solve_v14_dlr_transient_rk4(drake, hot_calm, 600.0, 900.0, 900.0, 1.0);
    const auto tr_rep = oracle_v7::verify_dlr_transient(drake, hot_calm, tr_rk4);
    if (!tr_rep.all_ok || tr_rep.max_temp_err_c >= 1e-6 || tr_rep.rel_energy_err >= 1e-6) {
        std::cerr << "[ERROR] v14 RK4 transient thermal ODE FAILED frozen v7 oracle!\n";
        global_ok = false;
    }

    const auto sweep = benchmark_v14_dlr_corridor_sweep(65536, threads);
    if (sweep.max_abs_diff_a >= 1e-11) {
        std::cerr << "[ERROR] v14 AVX2+OpenMP sweep parity FAILED!\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(2)
              << "[Drake-795-ACSR] Static(75C)=" << ss_stat_75.ampacity_a
              << " A | DLR(75C)=" << ss_dlr_75.ampacity_a
              << " A (+" << (100.0 * (ss_dlr_75.ampacity_a - ss_stat_75.ampacity_a) / ss_stat_75.ampacity_a)
              << "%) | DLR(100C)=" << ss_dlr_100.ampacity_a
              << " A | heat_res=" << std::scientific << ss_rep.heat_balance_residual_w_m << " W/m\n";
    std::cout << std::fixed << std::setprecision(2)
              << "[RK4-Transient 900s] 600A->900A: Tc " << tr_rk4.temp_c.front()
              << " -> " << tr_rk4.temp_c.back() << " C | max_err="
              << std::scientific << tr_rep.max_temp_err_c << " C | rel_E_err="
              << tr_rep.rel_energy_err << " | Oracle v7: " << (tr_rep.all_ok ? "PASS" : "FAIL") << "\n";
    std::cout << std::fixed << std::setprecision(3)
              << "[AVX2+OMP DLR Sweep] N=" << sweep.num_scenarios
              << " | scalar=" << sweep.scalar_ms << " ms -> avx2_omp=" << sweep.avx2_omp_ms
              << " ms (" << std::setprecision(2) << sweep.speedup_x << "x)"
              << " | max_diff=" << std::scientific << sweep.max_abs_diff_a << " A\n";

    // ------------------------------------------------------------------------
    // 3. Multi-Corridor DLR-Coupled Thermal-Constrained AC-OPF (14 / 30 / 118)
    // ------------------------------------------------------------------------
    std::cout << "\n--- 3. DLR-Coupled Thermal-Constrained AC-OPF (IEEE 14 / 30 / 118) ---\n";
    struct OPFRow {
        std::string name;
        int buses;
        int branches;
        DLROPFComparisonSolution sol;
        DLROPFOracleReport rep;
    };
    std::vector<OPFRow> opf_rows;
    for (const auto& prob : {make_ieee14_dlr_problem(),
                             make_ieee30_dlr_problem(),
                             make_ieee118_dlr_problem()}) {
        const auto sol = solve_v14_dlr_ac_opf(prob);
        const auto rep = oracle_v7::verify_dlr_ac_opf(prob, sol);
        if (!rep.all_ok ||
            rep.dlr_kirchhoff_mismatch_pu >= 1e-11 ||
            rep.max_heat_balance_err_w_m >= 1e-12 ||
            rep.temp_violations > 0) {
            std::cerr << "[ERROR] v14 DLR AC-OPF FAILED frozen v7 oracle on " << prob.name << "!\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << prob.name << "] " << prob.base_grid.buses.size() << "B/"
                  << prob.base_grid.branches.size() << "E"
                  << " | Cost: $" << rep.static_cost_per_hr << " -> $" << rep.dlr_cost_per_hr
                  << "/hr (-" << rep.cost_savings_pct << "%)"
                  << " | Ampacity: +" << rep.avg_ampacity_gain_pct << "% avg (+"
                  << rep.max_ampacity_gain_pct << "% max)"
                  << " | max_Tc=" << rep.max_conductor_temp_c << " C (<=75C)"
                  << " | AC_mis=" << std::scientific << rep.dlr_kirchhoff_mismatch_pu
                  << " | " << std::fixed << std::setprecision(2) << sol.runtime_ms << " ms"
                  << " | Oracle v7: " << (rep.all_ok ? "PASS" : "FAIL") << "\n";
        opf_rows.push_back({prob.name,
                            static_cast<int>(prob.base_grid.buses.size()),
                            static_cast<int>(prob.base_grid.branches.size()),
                            sol, rep});
    }

    // ------------------------------------------------------------------------
    // Write results/grid_v7_benchmarks.json
    // ------------------------------------------------------------------------
    {
        std::ofstream ofs("results/grid_v7_benchmarks.json");
        if (!ofs) {
            std::cerr << "[ERROR] Cannot open results/grid_v7_benchmarks.json\n";
            return 1;
        }
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v7.0.0\",\n";
        ofs << "  \"measured_on_silicon\": true,\n";
        ofs << "  \"gpu_measured\": false,\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"eigen_residual_tol\": 1e-12,\n";
        ofs << "  \"ieee738_heat_tol_w_m\": 1e-12,\n";
        ofs << "  \"ac_kirchhoff_tol_pu\": 1e-11,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

        // v13 modal stability
        ofs << "  \"modal_stability_v13\": [\n";
        for (size_t i = 0; i < modal_rows.size(); ++i) {
            const auto& r = modal_rows[i];
            const auto& rep = r.oracle_report;
            const auto& crit_mode = r.sol_before.modes[std::max(0, r.sol_before.critical_mode_idx)];
            ofs << "    {\n";
            ofs << "      \"system\": \"" << r.system_name << "\",\n";
            ofs << "      \"num_machines\": " << r.num_machines << ",\n";
            ofs << "      \"base_states\": " << r.base_states << ",\n";
            ofs << "      \"pss_states\": " << r.pss_states << ",\n";
            ofs << "      \"pss_units_installed\": " << r.pss_units_installed << ",\n";
            ofs << "      \"oracle_ok\": " << (rep.all_ok ? "true" : "false") << ",\n";
            ofs << "      \"critical_interarea_sigma_before\": " << crit_mode.sigma << ",\n";
            ofs << "      \"critical_interarea_omega_before\": " << crit_mode.omega << ",\n";
            ofs << "      \"critical_interarea_freq_hz\": " << rep.before_report.critical_interarea_freq_hz << ",\n";
            ofs << "      \"damping_before_pct\": " << (100.0 * rep.before_report.critical_interarea_damping) << ",\n";
            ofs << "      \"min_oscillatory_damping_after_pct\": " << (100.0 * rep.after_report.min_oscillatory_damping) << ",\n";
            ofs << "      \"best_K_pss\": " << r.best_K_pss << ",\n";
            ofs << "      \"best_T_w\": " << r.best_T_w << ",\n";
            ofs << "      \"best_T_1\": " << r.best_T_1 << ",\n";
            ofs << "      \"best_T_2\": " << r.best_T_2 << ",\n";
            ofs << "      \"max_right_residual\": " << std::scientific << std::max(rep.before_report.max_right_residual, rep.after_report.max_right_residual) << std::fixed << ",\n";
            ofs << "      \"max_left_residual\": " << std::scientific << std::max(rep.before_report.max_left_residual, rep.after_report.max_left_residual) << std::fixed << ",\n";
            ofs << "      \"trace_error\": " << std::scientific << std::max(rep.before_report.trace_error, rep.after_report.trace_error) << std::fixed << ",\n";
            ofs << "      \"max_participation_sum_err\": " << std::scientific << rep.after_report.max_participation_sum_err << std::fixed << ",\n";
            ofs << "      \"baseline_eigen_ms\": " << r.baseline_eigen_ms << ",\n";
            ofs << "      \"optimized_eigen_ms\": " << r.optimized_eigen_ms << ",\n";
            ofs << "      \"eigen_speedup_x\": " << r.eigen_speedup_x << ",\n";
            ofs << "      \"total_opt_ms\": " << r.total_opt_ms << "\n";
            ofs << "    }" << (i + 1 < modal_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        // v14 IEEE 738 electro-thermal & sweep
        ofs << "  \"ieee738_physics_v14\": {\n";
        ofs << "    \"conductor\": \"" << drake.name << "\",\n";
        ofs << "    \"static_ampacity_75c_a\": " << ss_stat_75.ampacity_a << ",\n";
        ofs << "    \"dlr_ampacity_75c_a\": " << ss_dlr_75.ampacity_a << ",\n";
        ofs << "    \"dlr_ampacity_100c_a\": " << ss_dlr_100.ampacity_a << ",\n";
        ofs << "    \"ampacity_gain_75c_pct\": " << (100.0 * (ss_dlr_75.ampacity_a - ss_stat_75.ampacity_a) / ss_stat_75.ampacity_a) << ",\n";
        ofs << "    \"steady_heat_residual_w_m\": " << std::scientific << ss_rep.heat_balance_residual_w_m << std::fixed << ",\n";
        ofs << "    \"steady_oracle_ok\": " << (ss_rep.all_ok ? "true" : "false") << ",\n";
        ofs << "    \"transient_rk4_t0_c\": " << tr_rk4.temp_c.front() << ",\n";
        ofs << "    \"transient_rk4_tend_c\": " << tr_rk4.temp_c.back() << ",\n";
        ofs << "    \"transient_max_temp_err_c\": " << std::scientific << tr_rep.max_temp_err_c << std::fixed << ",\n";
        ofs << "    \"transient_rel_energy_err\": " << std::scientific << tr_rep.rel_energy_err << std::fixed << ",\n";
        ofs << "    \"transient_oracle_ok\": " << (tr_rep.all_ok ? "true" : "false") << ",\n";
        ofs << "    \"corridor_sweep\": {\n";
        ofs << "      \"num_scenarios\": " << sweep.num_scenarios << ",\n";
        ofs << "      \"scalar_ms\": " << sweep.scalar_ms << ",\n";
        ofs << "      \"avx2_omp_ms\": " << sweep.avx2_omp_ms << ",\n";
        ofs << "      \"speedup_x\": " << sweep.speedup_x << ",\n";
        ofs << "      \"max_abs_diff_a\": " << std::scientific << sweep.max_abs_diff_a << std::fixed << ",\n";
        ofs << "      \"mean_ampacity_a\": " << sweep.mean_ampacity_a << "\n";
        ofs << "    }\n";
        ofs << "  },\n";

        // v14 DLR AC-OPF corridors
        ofs << "  \"dlr_ac_opf_v14\": [\n";
        for (size_t i = 0; i < opf_rows.size(); ++i) {
            const auto& o = opf_rows[i];
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << o.name << "\",\n";
            ofs << "      \"buses\": " << o.buses << ",\n";
            ofs << "      \"branches\": " << o.branches << ",\n";
            ofs << "      \"oracle_ok\": " << (o.rep.all_ok ? "true" : "false") << ",\n";
            ofs << "      \"static_cost_per_hr\": " << o.rep.static_cost_per_hr << ",\n";
            ofs << "      \"dlr_cost_per_hr\": " << o.rep.dlr_cost_per_hr << ",\n";
            ofs << "      \"cost_savings_pct\": " << o.rep.cost_savings_pct << ",\n";
            ofs << "      \"avg_ampacity_gain_pct\": " << o.rep.avg_ampacity_gain_pct << ",\n";
            ofs << "      \"max_ampacity_gain_pct\": " << o.rep.max_ampacity_gain_pct << ",\n";
            ofs << "      \"max_conductor_temp_c\": " << o.rep.max_conductor_temp_c << ",\n";
            ofs << "      \"temp_violations\": " << o.rep.temp_violations << ",\n";
            ofs << "      \"max_heat_balance_err_w_m\": " << std::scientific << o.rep.max_heat_balance_err_w_m << std::fixed << ",\n";
            ofs << "      \"static_kirchhoff_mismatch_pu\": " << std::scientific << o.rep.static_kirchhoff_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"dlr_kirchhoff_mismatch_pu\": " << std::scientific << o.rep.dlr_kirchhoff_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"runtime_ms\": " << o.sol.runtime_ms << "\n";
            ofs << "    }" << (i + 1 < opf_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ]\n";
        ofs << "}\n";
    }

    std::cout << "\n[DONE] Wrote results/grid_v7_benchmarks.json | Global Oracle Gate: "
              << (global_ok ? "PASS" : "FAIL") << "\n";
    return global_ok ? 0 : 1;
}
