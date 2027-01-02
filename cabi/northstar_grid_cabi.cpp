// ============================================================================
// NorthStar-Grid v11.0.0 — C ABI Implementation (libnorthstar_grid.so)
// Compiled with:
//   g++ -O3 -march=native -mavx2 -mfma -fopenmp -fPIC -shared -std=c++20 -Wall -Wextra -Werror
//       cabi/northstar_grid_cabi.cpp -o lib/libnorthstar_grid.so
// ============================================================================

#include "northstar_grid_cabi.h"

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v4_oracle.hpp"
#include "../oracle/grid_v5_oracle.hpp"
#include "../oracle/grid_v6_oracle.hpp"
#include "../oracle/grid_v7_oracle.hpp"
#include "../oracle/grid_v8_oracle.hpp"
#include "../oracle/grid_v9_oracle.hpp"
#include "../oracle/grid_v10_oracle.hpp"
#include "../oracle/grid_v11_oracle.hpp"
#include "../solvers/v2_rcm_sparse_pf.hpp"
#include "../solvers/v7_wls_state_estimation.hpp"
#include "../solvers/v9_continuation_pf.hpp"
#include "../solvers/v11_hvdc_ac_hybrid.hpp"
#include "../solvers/v12_three_phase_dist.hpp"
#include "../solvers/v13_modal_stability.hpp"
#include "../solvers/v14_ieee738_dlr_opf.hpp"
#include "../solvers/v15_microgrid_bess.hpp"
#include "../solvers/v16_gfm_vsm_stability.hpp"
#include "../solvers/v17_harmonic_thd_filter.hpp"
#include "../solvers/v18_blackstart_restoration.hpp"
#include "../solvers/v19_ac_opf_lmp.hpp"
#include "../solvers/v20_short_circuit_faults.hpp"
#include "../solvers/v21_voltage_collapse_cpf.hpp"
#include "../solvers/v22_multiarea_agc.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <omp.h>

namespace {

int32_t solve_grid_pf_rcm(const northstar::Grid& grid, ns_pf_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        using Clock = std::chrono::steady_clock;
        northstar::solvers::NRConfig cfg;
        cfg.tol_pu = 1e-12;
        northstar::solvers::RCMStats stats;
        const int threads = omp_get_max_threads();

        const auto t0 = Clock::now();
        const auto sol = northstar::solvers::solve_v2_rcm_sparse_pf(grid, cfg, nullptr, &stats, threads);
        const auto t1 = Clock::now();

        const auto rep = northstar::oracle::verify(grid, sol);

        out->converged = sol.converged ? 1 : 0;
        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->iterations = sol.iterations;
        out->buses = static_cast<int32_t>(grid.buses.size());
        out->branches = static_cast<int32_t>(grid.branches.size());
        out->bw_before = stats.bandwidth_before;
        out->bw_after = stats.bandwidth_after;
        out->lu_nnz = stats.lu_nnz;
        out->max_mismatch_pu = rep.max_mismatch_pu;
        out->min_v_pu = rep.min_v_pu;
        out->max_v_pu = rep.max_v_pu;
        out->total_load_mw = rep.total_load_mw;
        out->total_loss_mw = rep.total_loss_mw;
        out->solve_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

        if (!sol.converged) return NS_GRID_ERR_SOLVE_FAILED;
        if (!rep.all_ok) return NS_GRID_ERR_ORACLE_FAILED;
        return NS_GRID_OK;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

} // namespace

extern "C" {

NS_GRID_API const char* ns_grid_version(void) {
    return "11.0.0";
}

NS_GRID_API int32_t ns_grid_abi_version(void) {
    return NS_GRID_ABI_VERSION;
}

NS_GRID_API int32_t ns_grid_solve_ieee30(ns_pf_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    try {
        const auto grid = northstar::data::make_ieee30();
        return solve_grid_pf_rcm(grid, out);
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_solve_rcm_1000(ns_pf_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    try {
        const auto grid = northstar::data::make_grid1000();
        return solve_grid_pf_rcm(grid, out);
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_cpf_margin_ieee30(ns_cpf_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto grid = northstar::data::make_ieee30();
        const auto cpf = northstar::solvers::solve_v9_continuation_pf(grid);
        const auto rep = northstar::oracle_v5::verify_cpf(grid, cpf);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->num_points = rep.num_points;
        out->weakest_bus = cpf.weakest_bus;
        out->beyond_collapse_ok = rep.beyond_collapse_ok ? 1 : 0;
        out->lambda_max = cpf.lambda_max;
        out->base_load_mw = cpf.base_load_mw;
        out->max_load_mw = cpf.max_load_mw;
        out->margin_mw = cpf.margin_mw;
        out->weakest_v_pu = cpf.weakest_v_pu;
        out->max_mismatch_pu = rep.max_mismatch_pu;
        out->runtime_ms = cpf.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_wls_cyber_check_ieee30(double attack_sigma,
                                                   ns_wls_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto grid = northstar::data::make_ieee30();
        const double sigma = (attack_sigma > 0.0) ? attack_sigma : 25.0;
        const auto r = northstar::solvers::run_wls_cyber_attack_benchmark(grid, 202604, sigma);

        out->oracle_ok = (r.clean_oracle_ok && r.defense_oracle_ok) ? 1 : 0;
        out->attack_detected = r.attack_detected ? 1 : 0;
        out->exact_localized = r.exact_meter_localized ? 1 : 0;
        out->spoofed_idx = r.spoofed_meter_idx;
        out->total_measurements = r.total_measurements;
        out->pmu_count = r.pmu_count;
        out->j_pre = r.attacked_J_pre;
        out->j_post = r.cleaned_J_post;
        out->chi2_thr_pre = r.attacked_chi2_threshold;
        out->chi2_thr_post = r.cleaned_chi2_threshold;
        out->max_v_err_pu = r.cleaned_max_v_err_pu;
        out->grad_inf_post = r.cleaned_grad_inf;
        out->runtime_ms = r.runtime_ms;

        return (out->oracle_ok == 1) ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_hvdc_hybrid_ieee30(ns_hvdc_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto sys = northstar::solvers::make_ieee30_hvdc_4term();
        const auto sol = northstar::solvers::solve_v11_hvdc_ac_hybrid(sys);
        const auto rep = northstar::oracle_v6::verify_hvdc_hybrid(sys, sol);

        out->converged = sol.converged ? 1 : 0;
        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->iterations = sol.iterations;
        out->ac_buses = static_cast<int32_t>(sys.ac_grid.buses.size());
        out->dc_buses = static_cast<int32_t>(sys.dc_buses.size());
        out->converters = static_cast<int32_t>(sys.converters.size());
        out->max_ac_mismatch_pu = rep.max_ac_mismatch_pu;
        out->max_dc_mismatch_pu = rep.max_dc_mismatch_pu;
        out->max_conv_balance_err_pu = rep.max_conv_balance_err_pu;
        out->min_v_dc_pu = rep.min_v_dc_pu;
        out->max_v_dc_pu = rep.max_v_dc_pu;
        out->max_conv_loading_pct = rep.max_conv_loading_pct;
        out->total_dc_loss_mw = rep.total_dc_loss_mw;
        out->total_conv_loss_mw = rep.total_conv_loss_mw;
        out->wind_delivered_mw = std::abs(sol.P_ac_conv_pu[0]) * sys.ac_grid.base_mva;
        out->ai_dc_delivered_mw = sol.P_ac_conv_pu[1] * sys.ac_grid.base_mva;
        out->runtime_ms = sol.runtime_ms;

        if (!sol.converged) return NS_GRID_ERR_SOLVE_FAILED;
        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_3phase_rebalance_123(ns_3phase_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto f123 = northstar::solvers::make_ieee123_unbalanced_feeder();
        const auto r = northstar::solvers::optimize_v12_phase_rebalancing(f123);

        out->oracle_ok = (r.before_report.all_ok && r.after_report.all_ok) ? 1 : 0;
        out->num_nodes = r.num_nodes;
        out->num_lines = r.num_lines;
        out->nodes_rephased = r.nodes_rephased;
        out->vuf_before_pct = r.vuf_before_pct;
        out->vuf_after_pct = r.vuf_after_pct;
        out->vuf_reduction_pct = r.vuf_reduction_pct;
        out->loss_before_kw = r.loss_before_kw;
        out->loss_after_kw = r.loss_after_kw;
        out->loss_reduction_pct = r.loss_reduction_pct;
        out->min_v_after_pu = r.after_report.min_v_pu;
        out->max_v_after_pu = r.after_report.max_v_pu;
        out->max_mismatch_pu = r.after_report.max_mismatch_pu;
        out->runtime_ms = r.runtime_ms;

        return (out->oracle_ok == 1) ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_modal_pss_kundur(ns_modal_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto model = northstar::solvers::make_kundur_2area_4gen();
        const auto r = northstar::solvers::optimize_v13_pss_damping(model);
        const auto& rep = r.oracle_report;

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->num_machines = r.num_machines;
        out->base_states = r.base_states;
        out->pss_states = r.pss_states;
        out->interarea_freq_hz = rep.before_report.critical_interarea_freq_hz;
        out->damping_before_pct = 100.0 * rep.before_report.critical_interarea_damping;
        out->damping_after_pct = 100.0 * rep.after_report.min_oscillatory_damping;
        out->best_k_pss = r.best_K_pss;
        out->max_eigen_residual = std::max({rep.before_report.max_right_residual,
                                            rep.after_report.max_right_residual,
                                            rep.after_report.max_left_residual});
        out->max_part_sum_err = rep.after_report.max_participation_sum_err;
        out->eigen_speedup_x = r.eigen_speedup_x;
        out->runtime_ms = r.total_opt_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_dlr_opf_ieee30(ns_dlr_opf_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto prob = northstar::solvers::make_ieee30_dlr_problem();
        const auto sol = northstar::solvers::solve_v14_dlr_ac_opf(prob);
        const auto rep = northstar::oracle_v7::verify_dlr_ac_opf(prob, sol);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->buses = static_cast<int32_t>(prob.base_grid.buses.size());
        out->branches = static_cast<int32_t>(prob.base_grid.branches.size());
        out->temp_violations = rep.temp_violations;
        out->static_cost_per_hr = rep.static_cost_per_hr;
        out->dlr_cost_per_hr = rep.dlr_cost_per_hr;
        out->cost_savings_pct = rep.cost_savings_pct;
        out->avg_ampacity_gain_pct = rep.avg_ampacity_gain_pct;
        out->max_conductor_temp_c = rep.max_conductor_temp_c;
        out->max_heat_err_w_m = rep.max_heat_balance_err_w_m;
        out->dlr_kirchhoff_mis_pu = rep.dlr_kirchhoff_mismatch_pu;
        out->runtime_ms = sol.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_microgrid_bess_100mw(ns_microgrid_bess_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto prob = northstar::solvers::make_ai_dc_100mw_microgrid();
        const auto sol = northstar::solvers::solve_v15_microgrid_bess(prob);
        const auto rep = northstar::oracle_v8::verify_microgrid_bess(prob, sol);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->horizon_hours = prob.horizon_hours;
        out->naive_total_cost_usd = rep.naive_total_cost_usd;
        out->opt_total_cost_usd = rep.verified_total_cost_usd;
        out->opt_energy_cost_usd = rep.verified_energy_cost_usd;
        out->opt_demand_cost_usd = rep.verified_demand_cost_usd;
        out->cost_savings_pct = rep.cost_savings_pct;
        out->naive_peak_grid_mw = rep.naive_peak_grid_mw;
        out->opt_peak_grid_mw = rep.verified_peak_grid_mw;
        out->peak_reduction_pct = rep.peak_reduction_pct;
        out->max_power_balance_err_mw = rep.max_power_balance_err_mw;
        out->max_soc_err_mwh = rep.max_soc_err_mwh;
        out->end_soc_mwh = rep.end_soc_mwh;
        out->runtime_ms = sol.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_gfm_vsm_stability(ns_gfm_vsm_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto study = northstar::solvers::run_v16_gfm_vs_gfl_study();
        const auto& comp = study.oracle_report;

        out->oracle_ok = comp.all_ok ? 1 : 0;
        out->gfl_violates_nadir = comp.gfl_violates_nadir ? 1 : 0;
        out->gfm_meets_grid_code = comp.gfm_meets_grid_code ? 1 : 0;
        out->num_samples = static_cast<int32_t>(study.traj_gfm.t_s.size());
        out->gfl_nadir_hz = comp.gfl_report.verified_f_nadir_hz;
        out->gfl_max_rocof_hz_s = comp.gfl_report.verified_max_abs_rocof_hz_s;
        out->gfl_final_hz = comp.gfl_report.verified_f_final_hz;
        out->gfm_nadir_hz = comp.gfm_report.verified_f_nadir_hz;
        out->gfm_max_rocof_hz_s = comp.gfm_report.verified_max_abs_rocof_hz_s;
        out->gfm_final_hz = comp.gfm_report.verified_f_final_hz;
        out->max_traj_err_hz = std::max(comp.gfl_report.max_f_err_hz,
                                        comp.gfm_report.max_f_err_hz);
        out->runtime_ms = study.total_runtime_ms;

        return comp.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_harmonic_thd_ieee30(ns_harmonic_thd_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto prob = northstar::solvers::make_ieee30_ai_dc_harmonic_problem();
        const auto sol = northstar::solvers::solve_v17_harmonic_thd_filter(prob);
        const auto rep = northstar::oracle_v9::verify_harmonic_thd(prob, sol);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->buses = static_cast<int32_t>(prob.base_grid.buses.size());
        out->num_harmonics = static_cast<int32_t>(prob.harmonic_orders.size());
        out->num_filters = static_cast<int32_t>(sol.filters.size());
        out->buses_violating_before = rep.buses_violating_unfiltered;
        out->buses_violating_after = rep.buses_violating_filtered;
        out->worst_bus_before = rep.worst_bus_unfiltered;
        out->worst_bus_after = rep.worst_bus_filtered;
        out->max_thd_before_pct = rep.verified_max_thd_unfiltered_pct;
        out->max_thd_after_pct = rep.verified_max_thd_filtered_pct;
        out->thd_reduction_pct = rep.thd_reduction_pct;
        out->total_filter_mvar = rep.verified_total_filter_mvar;
        out->max_unfiltered_res_pu = rep.max_unfiltered_residual_pu;
        out->max_filtered_res_pu = rep.max_filtered_residual_pu;
        out->fundamental_pf_mis_pu = rep.fundamental_pf_mismatch_pu;
        out->runtime_ms = sol.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_blackstart_restore(int32_t ieee_buses,
                                               ns_blackstart_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        northstar::BlackStartProblem prob;
        int steps = 8;
        if (ieee_buses == 14) {
            prob = northstar::solvers::make_ieee14_blackstart_problem();
            steps = 6;
        } else if (ieee_buses == 30) {
            prob = northstar::solvers::make_ieee30_blackstart_problem();
            steps = 8;
        } else {
            return NS_GRID_ERR_SOLVE_FAILED;
        }
        const auto plan = northstar::solvers::solve_v18_blackstart_restoration(prob, steps);
        const auto rep = northstar::oracle_v9::verify_blackstart_restoration(prob, plan);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->buses = static_cast<int32_t>(prob.base_grid.buses.size());
        out->num_steps = rep.num_steps;
        out->steps_passed = rep.steps_passed;
        out->total_trips = rep.total_trips;
        out->total_load_mw = rep.total_load_mw;
        out->total_critical_mw = rep.total_critical_mw;
        out->final_critical_pct = rep.final_restored_critical_pct;
        out->final_total_pct = rep.final_restored_total_pct;
        out->worst_mismatch_pu = rep.worst_mismatch_pu;
        out->min_v_pu = rep.min_v_pu_across_steps;
        out->max_v_pu = rep.max_v_pu_across_steps;
        out->max_line_loading_pct = rep.max_line_loading_pct;
        out->runtime_ms = plan.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_lmp_opf_ieee30(ns_lmp_opf_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto prob = northstar::solvers::make_ieee30_congested_lmp_problem();
        const auto sol = northstar::solvers::solve_v19_ac_opf_lmp(prob);
        const auto rep = northstar::oracle_v10::verify_ac_opf_lmp(prob, sol);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->buses = static_cast<int32_t>(prob.grid.buses.size());
        out->binding_thermal_lines = rep.binding_thermal_lines;
        out->unconstrained_gens = rep.unconstrained_gens;
        out->total_cost_hr = rep.verified_total_cost_hr;
        out->lambda_energy = sol.lambda_energy;
        out->min_lmp = rep.min_lmp;
        out->max_lmp = rep.max_lmp;
        out->lmp_spread = rep.lmp_spread;
        out->merchandising_surplus_hr = rep.verified_merchandising_surplus_hr;
        out->congestion_rent_hr = rep.verified_congestion_rent_hr;
        out->ac_max_mismatch_pu = rep.ac_max_mismatch_pu;
        out->max_lmp_oracle_err = rep.max_lmp_oracle_err;
        out->max_kkt_err = rep.max_kkt_stationarity_err;
        out->runtime_ms = sol.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_short_circuit_ieee30(ns_short_circuit_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto prob = northstar::solvers::make_ieee30_short_circuit_problem();
        const auto sol = northstar::solvers::solve_v20_short_circuit(prob);
        const auto rep = northstar::oracle_v10::verify_short_circuit(prob, sol);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->buses = static_cast<int32_t>(prob.grid.buses.size());
        out->total_faults = rep.total_faults_checked;
        out->faults_passed = rep.faults_passed;
        out->breaker_violations = rep.breaker_violations;
        out->worst_fault_bus = rep.worst_fault_bus;
        out->worst_fault_type = static_cast<int32_t>(rep.worst_fault_type);
        out->system_max_fault_ka = rep.system_max_fault_ka;
        out->max_breaker_duty_pct = rep.max_breaker_duty_pct;
        out->min_breaker_margin_ka = rep.min_breaker_margin_ka;
        out->max_zbus_inv_err = rep.max_zbus_inv_err;
        out->max_abc_i_err_pu = rep.max_abc_i_err_pu;
        out->max_abc_v_err_pu = rep.max_abc_v_err_pu;
        out->max_bolted_boundary_err_pu = rep.max_bolted_boundary_err_pu;
        out->runtime_ms = sol.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_voltage_collapse_cpf_ieee30(
    ns_voltage_collapse_var_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto prob = northstar::solvers::make_ieee30_voltage_collapse_problem();
        const auto sol = northstar::solvers::solve_v21_voltage_collapse_var(prob);
        const auto rep = northstar::oracle_v11::verify_voltage_collapse_var(prob, sol);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->buses = static_cast<int32_t>(prob.grid.buses.size());
        out->weakest_bus = rep.base_report.weakest_bus_verified;
        out->var_buses_used = static_cast<int32_t>(sol.var_allocations.size());
        out->base_lambda_max = rep.base_report.lambda_max_verified;
        out->comp_lambda_max = rep.comp_report.lambda_max_verified;
        out->base_margin_mw = rep.base_report.margin_mw_verified;
        out->comp_margin_mw = rep.comp_report.margin_mw_verified;
        out->margin_uplift_pct = rep.verified_margin_uplift_pct;
        out->total_var_mvar = rep.verified_total_var_mvar;
        out->weakest_v_base_pu = rep.base_report.weakest_v_pu_verified;
        out->sigma_min_base = rep.base_report.sigma_min_base_verified;
        out->sigma_min_nose = rep.base_report.sigma_min_nose_verified;
        out->det_ratio_nose_over_base = rep.base_report.det_ratio_verified;
        out->max_kirchhoff_mismatch_pu =
            std::max(rep.base_report.max_mismatch_pu, rep.comp_report.max_mismatch_pu);
        out->runtime_ms = sol.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

NS_GRID_API int32_t ns_grid_multiarea_agc_bench(
    ns_multiarea_agc_result_t* out) {
    if (!out) return NS_GRID_ERR_NULL_ARG;
    std::memset(out, 0, sizeof(*out));
    try {
        const auto cmp = northstar::solvers::solve_v22_agc_comparison(3, 100.0);
        const auto rep = northstar::oracle_v11::verify_multiarea_agc_comparison(
            cmp.sys_droop, cmp.traj_droop, cmp.sys_agc, cmp.traj_agc);

        out->oracle_ok = rep.all_ok ? 1 : 0;
        out->num_areas = static_cast<int32_t>(cmp.sys_agc.areas.size());
        out->nerc_bal001_ok = rep.agc_report.nadir_nerc_ok ? 1 : 0;
        out->load_step_mw = 100.0;
        out->droop_nadir_hz = rep.droop_report.verified_min_nadir_hz;
        out->droop_ss_freq_err_hz = rep.droop_report.verified_max_abs_ss_freq_err_hz;
        out->droop_ss_tie_mw = rep.droop_report.verified_max_abs_ss_tie_mw;
        out->agc_nadir_hz = rep.agc_report.verified_min_nadir_hz;
        out->agc_ss_freq_err_hz = rep.agc_report.verified_max_abs_ss_freq_err_hz;
        out->agc_ss_ace_pu = rep.agc_report.verified_max_abs_ss_ace_pu;
        out->agc_ss_tie_mw = rep.agc_report.verified_max_abs_ss_tie_mw;
        out->max_traj_err =
            std::max(rep.droop_report.max_traj_err, rep.agc_report.max_traj_err);
        out->runtime_ms = cmp.runtime_ms;

        return rep.all_ok ? NS_GRID_OK : NS_GRID_ERR_ORACLE_FAILED;
    } catch (...) {
        return NS_GRID_ERR_EXCEPTION;
    }
}

} // extern "C"
