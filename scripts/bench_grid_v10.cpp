// ============================================================================
// NorthStar-Grid v10.0.0 — AC-OPF LMP Decomposition & FTR Adequacy (v19) &
//                          IEC 60909 3-Phase Short-Circuit Fault Analysis (v20)
//                          4-Core AVX2+OpenMP Benchmark Suite
// Writes results/grid_v10_benchmarks.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../oracle/grid_v10_oracle.hpp"
#include "../solvers/v19_ac_opf_lmp.hpp"
#include "../solvers/v20_short_circuit_faults.hpp"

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

static const char* fault_type_name(FaultType t) {
    switch (t) {
        case FaultType::THREE_PHASE: return "3PH";
        case FaultType::SLG: return "SLG";
        case FaultType::LL: return "LL";
        case FaultType::DLG: return "DLG";
    }
    return "UNKNOWN";
}

int main() {
    const int threads = omp_get_max_threads();
    std::cout << "====================================================================\n";
    std::cout << " NorthStar-Grid v10.0.0 — AC-OPF LMP (v19) & Short-Circuit (v20)\n";
    std::cout << " OpenMP Threads: " << threads
              << " | Frozen Oracle v10 (KKT<1e-6, Y*Z=I<1e-12, Fault<1e-11)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. v19: AC-OPF Locational Marginal Pricing (LMP) & FTR Revenue Adequacy
    // ------------------------------------------------------------------------
    std::cout << "--- 1. AC-OPF LMP Decomposition & FTR Revenue Adequacy (v19) ---\n";
    const auto lmp14_p = make_ieee14_congested_lmp_problem();
    const auto lmp14_s = solve_v19_ac_opf_lmp(lmp14_p);
    const auto lmp14_r = oracle_v10::verify_ac_opf_lmp(lmp14_p, lmp14_s);

    const auto lmp30_p = make_ieee30_congested_lmp_problem();
    const auto lmp30_s = solve_v19_ac_opf_lmp(lmp30_p);
    const auto lmp30_r = oracle_v10::verify_ac_opf_lmp(lmp30_p, lmp30_s);

    if (!lmp14_r.all_ok || lmp14_r.max_kkt_stationarity_err >= 1e-8 ||
        lmp14_r.verified_merchandising_surplus_hr < 0.0) {
        std::cerr << "[ERROR] v19 IEEE-14 LMP FAILED frozen v10 oracle!\n";
        global_ok = false;
    }
    if (!lmp30_r.all_ok || lmp30_r.max_kkt_stationarity_err >= 1e-8 ||
        lmp30_r.verified_merchandising_surplus_hr < 0.0) {
        std::cerr << "[ERROR] v19 IEEE-30 LMP FAILED frozen v10 oracle!\n";
        global_ok = false;
    }

    const auto lmp_sw = benchmark_v19_lmp_sweep(64, threads);
    if (lmp_sw.levels_oracle_passed != lmp_sw.num_levels ||
        lmp_sw.max_lmp_diff >= 1e-11 ||
        lmp_sw.speedup_x < 1.5) {
        std::cerr << "[ERROR] v19 64-load-level LMP sweep FAILED parity/oracle/speedup ("
                  << lmp_sw.speedup_x << "x)!\n";
        global_ok = false;
    }

    auto print_lmp = [](const LmpOpfProblem& p, const LmpOpfSolution& s,
                        const LmpOpfOracleReport& r) {
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << p.name << "] Cost=$" << r.verified_total_cost_hr
                  << "/hr | Energy=$" << s.lambda_energy
                  << " | LMP=$" << r.min_lmp << "..$" << r.max_lmp
                  << "/MWh (spread $" << r.lmp_spread << ") | Binding="
                  << r.binding_thermal_lines << " | FTR Surplus=$"
                  << r.verified_merchandising_surplus_hr << "/hr | KKT="
                  << std::scientific << std::setprecision(2) << r.max_kkt_stationarity_err
                  << " | AC_mis=" << r.ac_max_mismatch_pu
                  << " | " << std::fixed << std::setprecision(2) << s.runtime_ms
                  << " ms | Oracle v10: " << (r.all_ok ? "PASS" : "FAIL") << "\n";
    };
    print_lmp(lmp14_p, lmp14_s, lmp14_r);
    print_lmp(lmp30_p, lmp30_s, lmp30_r);
    std::cout << std::fixed << std::setprecision(2)
              << "[v19 64-Load-Level LMP Sweep] " << lmp_sw.serial_ms << " -> " << lmp_sw.omp_ms
              << " ms (" << lmp_sw.speedup_x << "x) | passed="
              << lmp_sw.levels_oracle_passed << "/" << lmp_sw.num_levels
              << " | avgLMP=$" << lmp_sw.min_avg_lmp << "..$" << lmp_sw.max_avg_lmp
              << " | diff=" << std::scientific << lmp_sw.max_lmp_diff << "\n";

    // ------------------------------------------------------------------------
    // 2. v20: IEC 60909 Symmetrical-Component 3-Phase Short-Circuit Analysis
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. IEC 60909 Symmetrical-Component 3-Phase Short-Circuit (v20) ---\n";
    const auto sc14_p = make_ieee14_short_circuit_problem();
    const auto sc14_s = solve_v20_short_circuit(sc14_p);
    const auto sc14_r = oracle_v10::verify_short_circuit(sc14_p, sc14_s);

    const auto sc30_p = make_ieee30_short_circuit_problem();
    const auto sc30_s = solve_v20_short_circuit(sc30_p);
    const auto sc30_r = oracle_v10::verify_short_circuit(sc30_p, sc30_s);

    if (!sc14_r.all_ok || sc14_r.total_faults_checked != 56 ||
        sc14_r.max_zbus_inv_err >= 1e-12 || sc14_r.max_abc_v_err_pu >= 1e-11) {
        std::cerr << "[ERROR] v20 IEEE-14 Short-Circuit FAILED frozen v10 oracle!\n";
        global_ok = false;
    }
    if (!sc30_r.all_ok || sc30_r.total_faults_checked != 120 ||
        sc30_r.max_zbus_inv_err >= 1e-12 || sc30_r.max_abc_v_err_pu >= 1e-11) {
        std::cerr << "[ERROR] v20 IEEE-30 Short-Circuit FAILED frozen v10 oracle!\n";
        global_ok = false;
    }

    const auto sc_sw = benchmark_v20_fault_sweep(64, threads);
    if (sc_sw.topologies_oracle_passed != sc_sw.num_topologies ||
        sc_sw.max_ka_diff >= 1e-12 ||
        sc_sw.speedup_x < 1.5) {
        std::cerr << "[ERROR] v20 64-topology fault sweep FAILED parity/oracle/speedup ("
                  << sc_sw.speedup_x << "x)!\n";
        global_ok = false;
    }

    auto print_sc = [](const ShortCircuitProblem& p, const ShortCircuitSolution& s,
                       const ShortCircuitOracleReport& r) {
        std::cout << std::fixed << std::setprecision(2)
                  << "[" << p.name << "] " << r.faults_passed << "/" << r.total_faults_checked
                  << " faults PASS | Max I''k=" << r.system_max_fault_ka
                  << " kA (Bus " << r.worst_fault_bus << ", "
                  << fault_type_name(r.worst_fault_type) << ") | Max Duty="
                  << r.max_breaker_duty_pct << "% | Min Margin="
                  << r.min_breaker_margin_ka << " kA | ||YZ-I||="
                  << std::scientific << std::setprecision(2) << r.max_zbus_inv_err
                  << " | V_err=" << r.max_abc_v_err_pu
                  << " | " << std::fixed << std::setprecision(2) << s.runtime_ms
                  << " ms | Oracle v10: " << (r.all_ok ? "PASS" : "FAIL") << "\n";
    };
    print_sc(sc14_p, sc14_s, sc14_r);
    print_sc(sc30_p, sc30_s, sc30_r);
    std::cout << std::fixed << std::setprecision(2)
              << "[v20 64-Topology Fault Sweep (" << (sc_sw.num_topologies * sc_sw.faults_per_topology)
              << " faults)] " << sc_sw.serial_ms << " -> " << sc_sw.omp_ms
              << " ms (" << sc_sw.speedup_x << "x) | passed="
              << sc_sw.topologies_oracle_passed << "/" << sc_sw.num_topologies
              << " | max_kA=" << sc_sw.min_sys_max_ka << ".." << sc_sw.max_sys_max_ka
              << " | diff=" << std::scientific << sc_sw.max_ka_diff << " kA\n";

    // ------------------------------------------------------------------------
    // Emit results/grid_v10_benchmarks.json
    // ------------------------------------------------------------------------
    std::ofstream jf("results/grid_v10_benchmarks.json");
    jf << std::setprecision(12);
    jf << "{\n";
    jf << "  \"engine\": \"NorthStar-Grid v10.0.0\",\n";
    jf << "  \"measured_on_silicon\": true,\n";
    jf << "  \"gpu_measured\": false,\n";
    jf << "  \"omp_threads\": " << threads << ",\n";
    jf << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

    auto write_lmp = [&](const LmpOpfProblem& p, const LmpOpfSolution& s,
                         const LmpOpfOracleReport& r, bool trailing_comma) {
        jf << "    {\n";
        jf << "      \"grid\": \"" << p.name << "\",\n";
        jf << "      \"buses\": " << p.grid.buses.size() << ",\n";
        jf << "      \"oracle_ok\": " << (r.all_ok ? "true" : "false") << ",\n";
        jf << "      \"binding_thermal_lines\": " << r.binding_thermal_lines << ",\n";
        jf << "      \"unconstrained_gens\": " << r.unconstrained_gens << ",\n";
        jf << "      \"total_cost_hr\": " << r.verified_total_cost_hr << ",\n";
        jf << "      \"lambda_energy\": " << s.lambda_energy << ",\n";
        jf << "      \"min_lmp\": " << r.min_lmp << ",\n";
        jf << "      \"max_lmp\": " << r.max_lmp << ",\n";
        jf << "      \"lmp_spread\": " << r.lmp_spread << ",\n";
        jf << "      \"load_payment_hr\": " << r.verified_load_payment_hr << ",\n";
        jf << "      \"gen_revenue_hr\": " << r.verified_gen_revenue_hr << ",\n";
        jf << "      \"merchandising_surplus_hr\": " << r.verified_merchandising_surplus_hr << ",\n";
        jf << "      \"congestion_rent_hr\": " << r.verified_congestion_rent_hr << ",\n";
        jf << "      \"loss_surplus_hr\": " << r.verified_loss_surplus_hr << ",\n";
        jf << "      \"ac_max_mismatch_pu\": " << r.ac_max_mismatch_pu << ",\n";
        jf << "      \"max_lmp_sum_err\": " << r.max_lmp_sum_err << ",\n";
        jf << "      \"max_lmp_oracle_err\": " << r.max_lmp_oracle_err << ",\n";
        jf << "      \"max_kkt_stationarity_err\": " << r.max_kkt_stationarity_err << ",\n";
        jf << "      \"max_comp_slack_err\": " << r.max_comp_slack_err << ",\n";
        jf << "      \"runtime_ms\": " << s.runtime_ms << ",\n";
        jf << "      \"bus_lmp_profile\": [\n";
        for (size_t i = 0; i < p.grid.buses.size(); ++i) {
            jf << "        {\"bus\": " << i
               << ", \"lmp\": " << r.verified_lmp[i]
               << ", \"energy\": " << s.lambda_energy
               << ", \"congestion\": " << r.verified_lmp_cong[i]
               << ", \"loss\": " << r.verified_lmp_loss[i]
               << ", \"pd_mw\": " << p.grid.buses[i].pd_mw << "}"
               << (i + 1 < p.grid.buses.size() ? "," : "") << "\n";
        }
        jf << "      ]\n";
        jf << "    }" << (trailing_comma ? "," : "") << "\n";
    };

    jf << "  \"ac_opf_lmp_v19\": [\n";
    write_lmp(lmp14_p, lmp14_s, lmp14_r, true);
    write_lmp(lmp30_p, lmp30_s, lmp30_r, false);
    jf << "  ],\n";

    jf << "  \"lmp_sweep_v19\": {\n";
    jf << "    \"num_levels\": " << lmp_sw.num_levels << ",\n";
    jf << "    \"levels_oracle_passed\": " << lmp_sw.levels_oracle_passed << ",\n";
    jf << "    \"serial_ms\": " << lmp_sw.serial_ms << ",\n";
    jf << "    \"omp_ms\": " << lmp_sw.omp_ms << ",\n";
    jf << "    \"speedup_x\": " << lmp_sw.speedup_x << ",\n";
    jf << "    \"max_lmp_diff\": " << lmp_sw.max_lmp_diff << ",\n";
    jf << "    \"min_avg_lmp\": " << lmp_sw.min_avg_lmp << ",\n";
    jf << "    \"max_avg_lmp\": " << lmp_sw.max_avg_lmp << ",\n";
    jf << "    \"avg_merchandising_surplus_hr\": " << lmp_sw.avg_merchandising_surplus_hr << "\n";
    jf << "  },\n";

    auto write_sc = [&](const ShortCircuitProblem& p, const ShortCircuitSolution& s,
                        const ShortCircuitOracleReport& r, bool trailing_comma) {
        jf << "    {\n";
        jf << "      \"grid\": \"" << p.name << "\",\n";
        jf << "      \"buses\": " << p.grid.buses.size() << ",\n";
        jf << "      \"nominal_kv\": " << p.nominal_kv << ",\n";
        jf << "      \"c_factor\": " << p.c_factor << ",\n";
        jf << "      \"oracle_ok\": " << (r.all_ok ? "true" : "false") << ",\n";
        jf << "      \"total_faults_checked\": " << r.total_faults_checked << ",\n";
        jf << "      \"faults_passed\": " << r.faults_passed << ",\n";
        jf << "      \"breaker_violations\": " << r.breaker_violations << ",\n";
        jf << "      \"system_max_fault_ka\": " << r.system_max_fault_ka << ",\n";
        jf << "      \"worst_fault_bus\": " << r.worst_fault_bus << ",\n";
        jf << "      \"worst_fault_type\": \"" << fault_type_name(r.worst_fault_type) << "\",\n";
        jf << "      \"max_breaker_duty_pct\": " << r.max_breaker_duty_pct << ",\n";
        jf << "      \"min_breaker_margin_ka\": " << r.min_breaker_margin_ka << ",\n";
        jf << "      \"max_zbus_inv_err\": " << r.max_zbus_inv_err << ",\n";
        jf << "      \"max_abc_i_err_pu\": " << r.max_abc_i_err_pu << ",\n";
        jf << "      \"max_abc_v_err_pu\": " << r.max_abc_v_err_pu << ",\n";
        jf << "      \"max_bolted_boundary_err_pu\": " << r.max_bolted_boundary_err_pu << ",\n";
        jf << "      \"runtime_ms\": " << s.runtime_ms << ",\n";
        jf << "      \"bus_fault_profile\": [\n";
        for (size_t i = 0; i < p.grid.buses.size(); ++i) {
            const auto& f3 = s.faults[i * 4 + 0];
            const auto& f1 = s.faults[i * 4 + 1];
            const auto& f2 = s.faults[i * 4 + 2];
            const auto& fd = s.faults[i * 4 + 3];
            const auto& bk = s.breakers[i];
            jf << "        {\"bus\": " << i
               << ", \"i_3ph_ka\": " << f3.max_phase_i_ka
               << ", \"i_slg_ka\": " << f1.max_phase_i_ka
               << ", \"i_ll_ka\": " << f2.max_phase_i_ka
               << ", \"i_dlg_ka\": " << fd.max_phase_i_ka
               << ", \"breaker_ka\": " << bk.breaker_rating_ka
               << ", \"duty_pct\": " << bk.duty_pct
               << ", \"margin_ka\": " << bk.margin_ka << "}"
               << (i + 1 < p.grid.buses.size() ? "," : "") << "\n";
        }
        jf << "      ]\n";
        jf << "    }" << (trailing_comma ? "," : "") << "\n";
    };

    jf << "  \"short_circuit_v20\": [\n";
    write_sc(sc14_p, sc14_s, sc14_r, true);
    write_sc(sc30_p, sc30_s, sc30_r, false);
    jf << "  ],\n";

    jf << "  \"short_circuit_sweep_v20\": {\n";
    jf << "    \"num_topologies\": " << sc_sw.num_topologies << ",\n";
    jf << "    \"faults_per_topology\": " << sc_sw.faults_per_topology << ",\n";
    jf << "    \"total_faults\": " << (sc_sw.num_topologies * sc_sw.faults_per_topology) << ",\n";
    jf << "    \"topologies_oracle_passed\": " << sc_sw.topologies_oracle_passed << ",\n";
    jf << "    \"serial_ms\": " << sc_sw.serial_ms << ",\n";
    jf << "    \"omp_ms\": " << sc_sw.omp_ms << ",\n";
    jf << "    \"speedup_x\": " << sc_sw.speedup_x << ",\n";
    jf << "    \"max_ka_diff\": " << sc_sw.max_ka_diff << ",\n";
    jf << "    \"min_sys_max_ka\": " << sc_sw.min_sys_max_ka << ",\n";
    jf << "    \"max_sys_max_ka\": " << sc_sw.max_sys_max_ka << "\n";
    jf << "  }\n";
    jf << "}\n";
    jf.close();

    std::cout << "\nWrote results/grid_v10_benchmarks.json\n";
    std::cout << "Global v10 Oracle Gate: " << (global_ok ? "PASS" : "FAIL") << "\n";
    return global_ok ? 0 : 1;
}
