// ============================================================================
// NorthStar-Grid v5.0.0 — Continuation Power Flow (CPF) Voltage-Collapse Margin
//                         & Stochastic Multi-Scenario AC-OPF Benchmark Suite
// Writes results/grid_v5_results.json (measured_on_silicon: true, gpu_measured: false)
// Compiles cleanly with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v5_oracle.hpp"
#include "../solvers/v9_continuation_pf.hpp"
#include "../solvers/v10_stochastic_ac_opf.hpp"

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
    std::cout << " NorthStar-Grid v5.0.0 — CPF Voltage-Stability & Stochastic AC-OPF\n";
    std::cout << " OpenMP Threads: " << threads << " | Frozen Oracles: v1 (<1e-8) + v5 (<1e-10 CPF)\n";
    std::cout << "====================================================================\n\n";

    bool global_ok = true;

    // ------------------------------------------------------------------------
    // 1. Continuation Power Flow (CPF) P-V Nose Curve on IEEE-14, 30, 57 (v9)
    // ------------------------------------------------------------------------
    std::cout << "--- 1. Predictor-Corrector Continuation Power Flow (CPF, v9) ---\n";
    struct CPFRow {
        CPFResult cpf;
        CPFOracleReport rep;
        int buses = 0;
        int branches = 0;
        int gens = 0;
    };
    std::vector<CPFRow> cpf_rows;

    for (const auto& g : {data::make_ieee14(), data::make_ieee30(), data::make_ieee57()}) {
        CPFResult cpf = solve_v9_continuation_pf(g);
        CPFOracleReport rep = oracle_v5::verify_cpf(g, cpf);
        if (!rep.all_ok || rep.max_mismatch_pu >= 1e-10 || cpf.lambda_max <= 1.0) {
            std::cerr << "[ERROR] CPF FAILED frozen v5 oracle on " << g.name
                      << " (ok=" << rep.all_ok << ", mono=" << rep.monotonic_ok
                      << ", k=" << rep.kirchhoff_ok << ", beyond=" << rep.beyond_collapse_ok
                      << ", mis=" << rep.max_mismatch_pu << ")\n";
            global_ok = false;
        }
        std::cout << std::fixed << std::setprecision(4)
                  << "[" << g.name << "] lambda_max=" << cpf.lambda_max
                  << " | Base=" << std::setprecision(2) << cpf.base_load_mw
                  << " MW -> Max=" << cpf.max_load_mw
                  << " MW | Margin=+" << cpf.margin_mw << " MW"
                  << " | Weakest Bus " << cpf.weakest_bus
                  << " (V=" << std::setprecision(4) << cpf.weakest_v_pu << " p.u.)"
                  << " | pts=" << rep.num_points
                  << " | mis=" << std::scientific << std::setprecision(2) << rep.max_mismatch_pu
                  << std::fixed << std::setprecision(2)
                  << " | " << cpf.runtime_ms << " ms | Oracle v5: "
                  << (rep.all_ok ? "PASS" : "FAIL") << "\n";
        cpf_rows.push_back({std::move(cpf), std::move(rep),
                            static_cast<int>(g.buses.size()),
                            static_cast<int>(g.branches.size()),
                            static_cast<int>(g.gens.size())});
    }

    // ------------------------------------------------------------------------
    // 2. Stochastic Multi-Scenario AC-OPF (S = 5 Scenarios on IEEE-30, v10)
    // ------------------------------------------------------------------------
    std::cout << "\n--- 2. Two-Stage Stochastic Multi-Scenario AC-OPF (S=5, IEEE-30, v10) ---\n";
    Grid s_base;
    std::vector<StochasticScenario> s_scens;
    std::vector<double> s_rmax;
    make_ieee30_stochastic_suite(s_base, s_scens, s_rmax);

    const StochasticOPFBenchmarkResult stoch =
        solve_v10_stochastic_ac_opf(s_base, s_scens, s_rmax, 0.25, 45);

    if (!stoch.stoch_oracle_ok || stoch.stoch_scenarios_passed != 5 ||
        stoch.stoch_ramp_violations != 0 || stoch.stoch_thermal_violations != 0 ||
        stoch.stoch_voltage_violations != 0 ||
        stoch.stoch_expected_cost >= stoch.det_expected_cost ||
        stoch.stoch_cvar_95 >= stoch.det_cvar_95) {
        std::cerr << "[ERROR] Stochastic AC-OPF FAILED oracle or cost improvement gate!\n";
        global_ok = false;
    }

    std::cout << std::fixed << std::setprecision(2)
              << "[IEEE-30 Stochastic S=5] Det E[Cost]=$" << stoch.det_expected_cost
              << "/hr -> Stoch E[Cost]=$" << stoch.stoch_expected_cost
              << "/hr (-$" << stoch.expected_cost_savings_usd << "/hr, -"
              << stoch.expected_cost_savings_pct << "%)\n"
              << "  Det CVaR_95=$" << stoch.det_cvar_95
              << "/hr -> Stoch CVaR_95=$" << stoch.stoch_cvar_95
              << "/hr (-$" << stoch.cvar_95_savings_usd << "/hr, -"
              << stoch.cvar_95_savings_pct << "%)\n"
              << "  Base+Scenarios Verified: " << (stoch.stoch_oracle_report.base_oracle_ok ? 1 : 0)
              << "+" << stoch.stoch_scenarios_passed << "/6 | Ramp/Therm/Volt Viols: "
              << stoch.stoch_ramp_violations << "/" << stoch.stoch_thermal_violations << "/"
              << stoch.stoch_voltage_violations
              << " | Max Ramp Used=" << stoch.stoch_max_ramp_used_mw << " MW"
              << " | Worst Mis=" << std::scientific << std::setprecision(2)
              << stoch.stoch_worst_mismatch_pu << std::fixed << std::setprecision(2)
              << " | " << stoch.runtime_ms << " ms | Oracle v1+v5: "
              << (stoch.stoch_oracle_ok ? "PASS" : "FAIL") << "\n";

    // ------------------------------------------------------------------------
    // Write results/grid_v5_results.json
    // ------------------------------------------------------------------------
    {
        std::ofstream ofs("results/grid_v5_results.json");
        if (!ofs) {
            std::cerr << "[ERROR] Cannot open results/grid_v5_results.json\n";
            return 1;
        }
        ofs << std::fixed << std::setprecision(6);
        ofs << "{\n";
        ofs << "  \"engine\": \"NorthStar-Grid v5.0.0\",\n";
        ofs << "  \"measured_on_silicon\": true,\n";
        ofs << "  \"gpu_measured\": false,\n";
        ofs << "  \"omp_threads\": " << threads << ",\n";
        ofs << "  \"cpf_oracle_tol_pu\": 1e-10,\n";
        ofs << "  \"stoch_oracle_tol_pu\": 1e-8,\n";
        ofs << "  \"all_oracle_gates_passed\": " << (global_ok ? "true" : "false") << ",\n";

        // 1. CPF Voltage Collapse Margin
        ofs << "  \"cpf_voltage_stability\": [\n";
        for (size_t i = 0; i < cpf_rows.size(); ++i) {
            const auto& row = cpf_rows[i];
            const auto& c = row.cpf;
            const auto& r = row.rep;
            ofs << "    {\n";
            ofs << "      \"grid\": \"" << c.grid_name << "\",\n";
            ofs << "      \"buses\": " << row.buses << ",\n";
            ofs << "      \"branches\": " << row.branches << ",\n";
            ofs << "      \"generators\": " << row.gens << ",\n";
            ofs << "      \"num_points\": " << r.num_points << ",\n";
            ofs << "      \"lambda_max\": " << c.lambda_max << ",\n";
            ofs << "      \"base_load_mw\": " << c.base_load_mw << ",\n";
            ofs << "      \"max_load_mw\": " << c.max_load_mw << ",\n";
            ofs << "      \"margin_mw\": " << c.margin_mw << ",\n";
            ofs << "      \"weakest_bus\": " << c.weakest_bus << ",\n";
            ofs << "      \"weakest_v_pu\": " << c.weakest_v_pu << ",\n";
            ofs << "      \"max_mismatch_pu\": " << std::scientific << r.max_mismatch_pu << std::fixed << ",\n";
            ofs << "      \"beyond_test_lambda\": " << r.beyond_test_lambda << ",\n";
            ofs << "      \"beyond_collapse_ok\": " << (r.beyond_collapse_ok ? "true" : "false") << ",\n";
            ofs << "      \"oracle_ok\": " << (r.all_ok ? "true" : "false") << ",\n";
            ofs << "      \"runtime_ms\": " << c.runtime_ms << ",\n";
            ofs << "      \"pv_curve\": [\n";
            for (size_t k = 0; k < c.points.size(); ++k) {
                const auto& pt = c.points[k];
                const double wv = pt.V[static_cast<size_t>(c.weakest_bus)];
                ofs << "        {\"lambda\": " << pt.lambda
                    << ", \"load_mw\": " << (pt.lambda * c.base_load_mw)
                    << ", \"weakest_v_pu\": " << wv << "}"
                    << (k + 1 < c.points.size() ? "," : "") << "\n";
            }
            ofs << "      ]\n";
            ofs << "    }" << (i + 1 < cpf_rows.size() ? "," : "") << "\n";
        }
        ofs << "  ],\n";

        // 2. Stochastic Multi-Scenario AC-OPF
        ofs << "  \"stochastic_ac_opf\": {\n";
        ofs << "    \"grid\": \"" << stoch.grid_name << "\",\n";
        ofs << "    \"buses\": " << stoch.buses << ",\n";
        ofs << "    \"branches\": " << stoch.branches << ",\n";
        ofs << "    \"generators\": " << stoch.gens << ",\n";
        ofs << "    \"num_scenarios\": " << stoch.num_scenarios << ",\n";
        ofs << "    \"det_base_cost\": " << stoch.det_base_cost << ",\n";
        ofs << "    \"det_expected_cost\": " << stoch.det_expected_cost << ",\n";
        ofs << "    \"det_cvar_95\": " << stoch.det_cvar_95 << ",\n";
        ofs << "    \"det_scenarios_passed\": " << stoch.det_scenarios_passed << ",\n";
        ofs << "    \"det_ramp_violations\": " << stoch.det_ramp_violations << ",\n";
        ofs << "    \"det_oracle_ok\": " << (stoch.det_oracle_ok ? "true" : "false") << ",\n";
        ofs << "    \"stoch_base_cost\": " << stoch.stoch_base_cost << ",\n";
        ofs << "    \"stoch_expected_cost\": " << stoch.stoch_expected_cost << ",\n";
        ofs << "    \"stoch_cvar_95\": " << stoch.stoch_cvar_95 << ",\n";
        ofs << "    \"stoch_scenarios_passed\": " << stoch.stoch_scenarios_passed << ",\n";
        ofs << "    \"stoch_ramp_violations\": " << stoch.stoch_ramp_violations << ",\n";
        ofs << "    \"stoch_thermal_violations\": " << stoch.stoch_thermal_violations << ",\n";
        ofs << "    \"stoch_voltage_violations\": " << stoch.stoch_voltage_violations << ",\n";
        ofs << "    \"stoch_worst_mismatch_pu\": " << std::scientific << stoch.stoch_worst_mismatch_pu << std::fixed << ",\n";
        ofs << "    \"stoch_max_ramp_used_mw\": " << stoch.stoch_max_ramp_used_mw << ",\n";
        ofs << "    \"stoch_oracle_ok\": " << (stoch.stoch_oracle_ok ? "true" : "false") << ",\n";
        ofs << "    \"expected_cost_savings_usd\": " << stoch.expected_cost_savings_usd << ",\n";
        ofs << "    \"expected_cost_savings_pct\": " << stoch.expected_cost_savings_pct << ",\n";
        ofs << "    \"cvar_95_savings_usd\": " << stoch.cvar_95_savings_usd << ",\n";
        ofs << "    \"cvar_95_savings_pct\": " << stoch.cvar_95_savings_pct << ",\n";
        ofs << "    \"runtime_ms\": " << stoch.runtime_ms << ",\n";
        ofs << "    \"scenarios\": [\n";
        for (int s = 0; s < stoch.num_scenarios; ++s) {
            ofs << "      {\n";
            ofs << "        \"name\": \"" << stoch.scenario_names[s] << "\",\n";
            ofs << "        \"probability\": " << stoch.scenario_probs[s] << ",\n";
            ofs << "        \"load_mw\": " << stoch.scenario_loads_mw[s] << ",\n";
            ofs << "        \"det_cost_per_hr\": " << stoch.det_scenario_costs[s] << ",\n";
            ofs << "        \"stoch_cost_per_hr\": " << stoch.stoch_scenario_costs[s] << ",\n";
            ofs << "        \"stoch_max_loading_pct\": " << stoch.stoch_scenario_max_loading_pct[s] << ",\n";
            ofs << "        \"stoch_min_v_pu\": " << stoch.stoch_scenario_min_v_pu[s] << ",\n";
            ofs << "        \"stoch_oracle_ok\": "
                << (stoch.stoch_oracle_report.scenario_reports[s].all_ok ? "true" : "false") << "\n";
            ofs << "      }" << (s + 1 < stoch.num_scenarios ? "," : "") << "\n";
        }
        ofs << "    ]\n";
        ofs << "  }\n";
        ofs << "}\n";
    }

    if (!global_ok) {
        std::cerr << "[FAIL] One or more v5.0.0 oracle verification gates failed!\n";
        return 1;
    }
    std::cout << "\nALL NORTHSTAR-GRID v5.0.0 BENCHMARK & FROZEN ORACLE GATES PASSED.\n";
    return 0;
}
