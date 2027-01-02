#ifndef NORTHSTAR_GRID_CABI_H
#define NORTHSTAR_GRID_CABI_H

/* ============================================================================
 * NorthStar-Grid v11.0.0 — Stable Backwards-Compatible C ABI Header
 * (libnorthstar_grid.so, ABI v11 — 100% backwards compatible with v5..v10)
 * Pure C99/C11 interface for Python ctypes, Rust FFI, Go cgo, Julia, C#.
 * Every solver entrypoint independently verifies its output against the
 * frozen external FP64 physics oracles (v1, v4..v11) before returning.
 * ============================================================================ */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define NS_GRID_API __attribute__((visibility("default")))
#else
#define NS_GRID_API
#endif

#define NS_GRID_ABI_VERSION 11
#define NS_GRID_OK 0
#define NS_GRID_ERR_NULL_ARG -1
#define NS_GRID_ERR_SOLVE_FAILED -2
#define NS_GRID_ERR_ORACLE_FAILED -3
#define NS_GRID_ERR_EXCEPTION -4

typedef struct ns_pf_result_t {
    int32_t converged;          /* 1 if Newton-Raphson converged, 0 otherwise */
    int32_t oracle_ok;          /* 1 if frozen v1 oracle::verify passed, 0 otherwise */
    int32_t iterations;         /* Newton-Raphson iteration count */
    int32_t buses;              /* Number of buses */
    int32_t branches;           /* Number of branches */
    int32_t bw_before;          /* Natural matrix bandwidth before RCM */
    int32_t bw_after;           /* Matrix bandwidth after RCM permutation */
    int32_t lu_nnz;             /* Sparse LU factor nonzeros */
    double max_mismatch_pu;     /* Exact frozen-oracle max(|dP|, |dQ|) in p.u. */
    double min_v_pu;            /* Minimum bus voltage magnitude (p.u.) */
    double max_v_pu;            /* Maximum bus voltage magnitude (p.u.) */
    double total_load_mw;       /* Total active load (MW) */
    double total_loss_mw;       /* Total active losses (MW) */
    double solve_ms;            /* Wall-clock solver runtime (ms) */
} ns_pf_result_t;

typedef struct ns_cpf_result_t {
    int32_t oracle_ok;          /* 1 if frozen v5 oracle_v5::verify_cpf passed */
    int32_t num_points;         /* Number of traced P-V curve points */
    int32_t weakest_bus;        /* 0-based index of weakest bus at nose */
    int32_t beyond_collapse_ok; /* 1 if lambda_max + delta verified non-convergent */
    double lambda_max;          /* Saddle-node bifurcation nose loading factor */
    double base_load_mw;        /* Base total load (MW) */
    double max_load_mw;         /* Maximum loadability at nose (MW) */
    double margin_mw;           /* Voltage stability margin (MW) */
    double weakest_v_pu;        /* Weakest bus voltage at nose (p.u.) */
    double max_mismatch_pu;     /* Worst scaled Kirchhoff mismatch across curve (p.u.) */
    double runtime_ms;          /* Wall-clock CPF runtime (ms) */
} ns_cpf_result_t;

typedef struct ns_wls_result_t {
    int32_t oracle_ok;          /* 1 if frozen v4 oracle_v4::verify_bad_data_defense passed */
    int32_t attack_detected;    /* 1 if Chi-Square alarm triggered */
    int32_t exact_localized;    /* 1 if 100% precision & recall meter localization */
    int32_t spoofed_idx;        /* 0-based index of spoofed meter */
    int32_t total_measurements; /* Total SCADA + PMU measurements */
    int32_t pmu_count;          /* Number of PMU synchrophasor measurements */
    double j_pre;               /* Pre-removal WLS objective J(x) */
    double j_post;              /* Post-removal cleaned WLS objective J(x) */
    double chi2_thr_pre;        /* Chi-Square 99% threshold pre-removal */
    double chi2_thr_post;       /* Chi-Square 99% threshold post-removal */
    double max_v_err_pu;        /* Post-removal max |V_hat - V_true| (p.u.) */
    double grad_inf_post;       /* Post-removal ||H^T R^-1 r||_inf */
    double runtime_ms;          /* Wall-clock WLS defense runtime (ms) */
} ns_wls_result_t;

typedef struct ns_hvdc_result_t {
    int32_t converged;               /* 1 if sequential AC-DC solver converged */
    int32_t oracle_ok;               /* 1 if frozen v6 oracle_v6::verify_hvdc_hybrid passed */
    int32_t iterations;              /* Outer AC-DC coupling iterations */
    int32_t ac_buses;                /* Number of AC buses (30) */
    int32_t dc_buses;                /* Number of DC terminals (4) */
    int32_t converters;              /* Number of VSC converters (4) */
    double max_ac_mismatch_pu;       /* Frozen v6 oracle AC Kirchhoff mismatch (p.u.) */
    double max_dc_mismatch_pu;       /* Frozen v6 oracle DC Kirchhoff mismatch (p.u.) */
    double max_conv_balance_err_pu;  /* Frozen v6 oracle VSC power conservation err (p.u.) */
    double min_v_dc_pu;              /* Minimum DC terminal voltage (p.u.) */
    double max_v_dc_pu;              /* Maximum DC terminal voltage (p.u.) */
    double max_conv_loading_pct;     /* Peak VSC MVA loading (%) */
    double total_dc_loss_mw;         /* Total DC cable active losses (MW) */
    double total_conv_loss_mw;       /* Total VSC converter active losses (MW) */
    double wind_delivered_mw;        /* Offshore wind power rectified into HVDC (MW) */
    double ai_dc_delivered_mw;       /* Active power delivered to AI Data-Center bus (MW) */
    double runtime_ms;               /* Wall-clock solver runtime (ms) */
} ns_hvdc_result_t;

typedef struct ns_3phase_result_t {
    int32_t oracle_ok;          /* 1 if frozen v6 oracle passed (post-rebalance + IEC VUF <= 2%) */
    int32_t num_nodes;          /* Number of 3-phase nodes (123) */
    int32_t num_lines;          /* Number of mutually-coupled 3-phase lines (122) */
    int32_t nodes_rephased;     /* Number of load nodes re-phased by optimizer */
    double vuf_before_pct;      /* Pre-rebalance peak Fortescue IEC VUF (%) */
    double vuf_after_pct;       /* Post-rebalance peak Fortescue IEC VUF (%) */
    double vuf_reduction_pct;   /* Relative VUF reduction (%) */
    double loss_before_kw;      /* Pre-rebalance 3-phase feeder active loss (kW) */
    double loss_after_kw;       /* Post-rebalance 3-phase feeder active loss (kW) */
    double loss_reduction_pct;  /* Relative feeder loss reduction (%) */
    double min_v_after_pu;      /* Post-rebalance minimum phase voltage (p.u.) */
    double max_v_after_pu;      /* Post-rebalance maximum phase voltage (p.u.) */
    double max_mismatch_pu;     /* Frozen v6 oracle 3-phase Kirchhoff mismatch (p.u.) */
    double runtime_ms;          /* Wall-clock optimization + BFS runtime (ms) */
} ns_3phase_result_t;

typedef struct ns_modal_result_t {
    int32_t oracle_ok;          /* 1 if frozen v7 oracle_v7::verify_pss_stabilization passed */
    int32_t num_machines;       /* Number of generators (4 for Kundur 2-area) */
    int32_t base_states;        /* Base electromechanical state count (16) */
    int32_t pss_states;         /* Closed-loop PSS state count (24) */
    double interarea_freq_hz;   /* Critical inter-area mode frequency (Hz) */
    double damping_before_pct;  /* Pre-PSS inter-area damping ratio (%) */
    double damping_after_pct;   /* Post-PSS minimum oscillatory damping ratio (%) */
    double best_k_pss;          /* Optimal IEEE PSS1A gain */
    double max_eigen_residual;  /* Max right/left eigenvector residual ||Av - lv||_inf */
    double max_part_sum_err;    /* Max |sum_k p_{ki} - 1| participation error */
    double eigen_speedup_x;     /* Optimized vs baseline eigensolver speedup */
    double runtime_ms;          /* Total PSS optimization runtime (ms) */
} ns_modal_result_t;

typedef struct ns_dlr_opf_result_t {
    int32_t oracle_ok;          /* 1 if frozen v7 oracle_v7::verify_dlr_ac_opf passed */
    int32_t buses;              /* Number of AC buses (30) */
    int32_t branches;           /* Number of AC branches (41) */
    int32_t temp_violations;    /* Count of lines with Tc > T_max (must be 0) */
    double static_cost_per_hr;  /* Static conservative rating AC-OPF cost ($/hr) */
    double dlr_cost_per_hr;     /* IEEE 738 DLR AC-OPF cost ($/hr) */
    double cost_savings_pct;    /* Relative cost reduction (%) */
    double avg_ampacity_gain_pct;/* Mean corridor ampacity gain vs static (%) */
    double max_conductor_temp_c;/* Peak steady-state conductor temperature (C) */
    double max_heat_err_w_m;    /* Max IEEE 738 heat balance residual (W/m) */
    double dlr_kirchhoff_mis_pu;/* Frozen v1/v7 AC Kirchhoff mismatch (p.u.) */
    double runtime_ms;          /* Wall-clock DLR AC-OPF runtime (ms) */
} ns_dlr_opf_result_t;

typedef struct ns_microgrid_bess_result_t {
    int32_t oracle_ok;                /* 1 if frozen v8 oracle_v8::verify_microgrid_bess passed */
    int32_t horizon_hours;            /* Dispatch horizon (24) */
    double naive_total_cost_usd;      /* Naive grid-only daily energy + demand cost ($) */
    double opt_total_cost_usd;        /* Optimized daily energy + demand cost ($) */
    double opt_energy_cost_usd;       /* Optimized daily energy + gas + BESS cost ($) */
    double opt_demand_cost_usd;       /* Optimized prorated daily peak demand charge ($) */
    double cost_savings_pct;          /* Relative daily cost savings vs naive (%) */
    double naive_peak_grid_mw;        /* Naive grid-only peak import (MW) */
    double opt_peak_grid_mw;          /* Optimized peak grid import (MW) */
    double peak_reduction_pct;        /* Relative peak grid reduction vs naive (%) */
    double max_power_balance_err_mw;  /* Frozen v8 oracle max nodal power balance err (MW) */
    double max_soc_err_mwh;           /* Frozen v8 oracle max BESS SoC recurrence err (MWh) */
    double end_soc_mwh;               /* End-of-day BESS SoC E(24) (MWh) */
    double runtime_ms;                /* Wall-clock optimizer runtime (ms) */
} ns_microgrid_bess_result_t;

typedef struct ns_gfm_vsm_result_t {
    int32_t oracle_ok;                /* 1 if frozen v8 oracle_v8::verify_gfm_vs_gfl passed */
    int32_t gfl_violates_nadir;       /* 1 if pure GFL collapses below 59.20 Hz */
    int32_t gfm_meets_grid_code;      /* 1 if GFM-VSM holds >= 59.50 Hz & |RoCoF| <= 1.0 Hz/s */
    int32_t num_samples;              /* Trajectory sample count (1001 for 10s @ 10ms) */
    double gfl_nadir_hz;              /* Pure GFL frequency nadir (Hz) */
    double gfl_max_rocof_hz_s;        /* Pure GFL peak |RoCoF| (Hz/s) */
    double gfl_final_hz;              /* Pure GFL t=10s frequency (Hz) */
    double gfm_nadir_hz;              /* GFM-VSM frequency nadir (Hz) */
    double gfm_max_rocof_hz_s;        /* GFM-VSM peak |RoCoF| (Hz/s) */
    double gfm_final_hz;              /* GFM-VSM t=10s frequency (Hz) */
    double max_traj_err_hz;           /* Max trajectory error vs fine-step frozen v8 oracle (Hz) */
    double runtime_ms;                /* Wall-clock GFL + GFM-VSM simulation runtime (ms) */
} ns_gfm_vsm_result_t;

typedef struct ns_harmonic_thd_result_t {
    int32_t oracle_ok;                /* 1 if frozen v9 oracle_v9::verify_harmonic_thd passed */
    int32_t buses;                    /* Number of AC buses (30) */
    int32_t num_harmonics;            /* Number of harmonic orders analyzed (4: 5,7,11,13) */
    int32_t num_filters;              /* Total shunt harmonic filter branches installed */
    int32_t buses_violating_before;   /* Buses exceeding 5.0% IEEE 519 THD before filtering */
    int32_t buses_violating_after;    /* Buses exceeding 5.0% IEEE 519 THD after filtering (0) */
    int32_t worst_bus_before;         /* 0-based worst-THD bus before filtering */
    int32_t worst_bus_after;          /* 0-based worst-THD bus after filtering */
    double max_thd_before_pct;        /* Unfiltered worst-bus THD_V (%) */
    double max_thd_after_pct;         /* Filtered worst-bus THD_V (%) */
    double thd_reduction_pct;         /* Relative worst-bus THD reduction (%) */
    double total_filter_mvar;         /* Total installed shunt filter MVAr */
    double max_unfiltered_res_pu;     /* Max ||Y_h V_h - I_h||_inf unfiltered (p.u.) */
    double max_filtered_res_pu;       /* Max ||Y_h V_h - I_h||_inf filtered (p.u.) */
    double fundamental_pf_mis_pu;     /* Fundamental AC PF Kirchhoff mismatch (p.u.) */
    double runtime_ms;                /* Wall-clock harmonic optimization runtime (ms) */
} ns_harmonic_thd_result_t;

typedef struct ns_blackstart_result_t {
    int32_t oracle_ok;                /* 1 if frozen v9 oracle_v9::verify_blackstart_restoration passed */
    int32_t buses;                    /* Number of grid buses (14 or 30) */
    int32_t num_steps;                /* Number of sequential energization steps (6 or 8) */
    int32_t steps_passed;             /* Steps passing all AC/connectivity/cranking checks */
    int32_t total_trips;              /* Number of de-energization trips (must be 0) */
    double total_load_mw;             /* Total system load restored (MW) */
    double total_critical_mw;         /* Total critical priority load restored (MW) */
    double final_critical_pct;        /* Final % of critical load restored (100.0) */
    double final_total_pct;           /* Final % of total load restored (100.0) */
    double worst_mismatch_pu;         /* Worst AC Kirchhoff mismatch across all steps (p.u.) */
    double min_v_pu;                  /* Minimum energized bus voltage across all steps (p.u.) */
    double max_v_pu;                  /* Maximum energized bus voltage across all steps (p.u.) */
    double max_line_loading_pct;      /* Peak branch thermal loading across all steps (%) */
    double runtime_ms;                /* Wall-clock restoration planning runtime (ms) */
} ns_blackstart_result_t;

/* v10.0.0: Exact AC-OPF LMP Decomposition & FTR Revenue Adequacy (v19) */
typedef struct ns_lmp_opf_result_t {
    int32_t oracle_ok;                /* 1 if frozen v10 verify_ac_opf_lmp passed */
    int32_t buses;                    /* Number of buses (30) */
    int32_t binding_thermal_lines;    /* Number of congested binding thermal lines */
    int32_t unconstrained_gens;       /* Number of interior unconstrained generators */
    double total_cost_hr;             /* Optimal generation cost ($/hr) */
    double lambda_energy;             /* Reference bus energy component ($/MWh) */
    double min_lmp;                   /* Minimum nodal LMP ($/MWh) */
    double max_lmp;                   /* Maximum nodal LMP ($/MWh) */
    double lmp_spread;                /* Nodal LMP spread max - min ($/MWh) */
    double merchandising_surplus_hr;  /* FTR merchandising surplus ($/hr, >= 0) */
    double congestion_rent_hr;        /* Congestion rent component ($/hr) */
    double ac_max_mismatch_pu;        /* Exact AC Kirchhoff mismatch (p.u.) */
    double max_lmp_oracle_err;        /* Max |LMP_sol - LMP_oracle| ($/MWh) */
    double max_kkt_err;               /* Max generator KKT stationarity error ($/MWh) */
    double runtime_ms;                /* Wall-clock AC-OPF LMP runtime (ms) */
} ns_lmp_opf_result_t;

/* v10.0.0: IEC 60909 Symmetrical-Component 3-Phase Short-Circuit Analysis (v20) */
typedef struct ns_short_circuit_result_t {
    int32_t oracle_ok;                /* 1 if frozen v10 verify_short_circuit passed */
    int32_t buses;                    /* Number of buses (30) */
    int32_t total_faults;             /* Total faults checked (buses * 4 = 120) */
    int32_t faults_passed;            /* Faults passing all Fortescue boundary checks */
    int32_t breaker_violations;       /* Circuit-breaker interrupting rating violations (0) */
    int32_t worst_fault_bus;          /* 0-based bus with highest symmetrical fault current */
    int32_t worst_fault_type;         /* 0=3PH, 1=SLG, 2=LL, 3=DLG */
    int32_t _pad;                     /* Alignment padding */
    double system_max_fault_ka;       /* Peak symmetrical fault current I''_k (kA) */
    double max_breaker_duty_pct;      /* Peak circuit-breaker interrupting duty (%) */
    double min_breaker_margin_ka;     /* Minimum breaker interrupting margin (kA) */
    double max_zbus_inv_err;          /* Max ||Y_bus^(s)*Z_bus^(s) - I||_inf */
    double max_abc_i_err_pu;          /* Max ABC phase fault current error (p.u.) */
    double max_abc_v_err_pu;          /* Max ABC phase voltage error (p.u.) */
    double max_bolted_boundary_err_pu;/* Max bolted-fault zero-V/I boundary error (p.u.) */
    double runtime_ms;                /* Wall-clock short-circuit analysis runtime (ms) */
} ns_short_circuit_result_t;

/* v11.0.0: Continuation Power Flow & Optimal Shunt VAR Margin Uplift (v21) */
typedef struct ns_voltage_collapse_var_result_t {
    int32_t oracle_ok;                /* 1 if frozen v11 verify_voltage_collapse_var passed */
    int32_t buses;                    /* Number of buses (30) */
    int32_t weakest_bus;              /* 0-based weakest bus at base nose */
    int32_t var_buses_used;           /* Number of PQ buses receiving shunt VAR */
    double base_lambda_max;           /* Uncompensated saddle-node bifurcation lambda_max */
    double comp_lambda_max;           /* VAR-compensated saddle-node bifurcation lambda_max */
    double base_margin_mw;            /* Uncompensated voltage-collapse margin (MW) */
    double comp_margin_mw;            /* Compensated voltage-collapse margin (MW) */
    double margin_uplift_pct;         /* Verified relative collapse-margin uplift (%) */
    double total_var_mvar;            /* Total shunt VAR installed (MVAr) */
    double weakest_v_base_pu;         /* Weakest bus voltage at base nose (p.u.) */
    double sigma_min_base;            /* Base-case Jacobian minimum singular value */
    double sigma_min_nose;            /* Nose-point Jacobian minimum singular value */
    double det_ratio_nose_over_base;  /* |det(J_nose)| / |det(J_base)| */
    double max_kirchhoff_mismatch_pu; /* Worst AC Kirchhoff mismatch across curves (p.u.) */
    double runtime_ms;                /* Wall-clock CPF+VAR runtime (ms) */
} ns_voltage_collapse_var_result_t;

/* v11.0.0: Multi-Area Interconnected Tie-Line AGC Frequency Restoration (v22) */
typedef struct ns_multiarea_agc_result_t {
    int32_t oracle_ok;                /* 1 if frozen v11 verify_multiarea_agc_comparison passed */
    int32_t num_areas;                /* Number of interconnected areas (3) */
    int32_t nerc_bal001_ok;           /* 1 if AGC frequency nadir > 59.5 Hz */
    int32_t _pad;                     /* Alignment padding */
    double load_step_mw;              /* AI-campus step disturbance magnitude (100 MW) */
    double droop_nadir_hz;            /* Uncontrolled droop frequency nadir (Hz) */
    double droop_ss_freq_err_hz;      /* Uncontrolled droop steady-state |df| (Hz) */
    double droop_ss_tie_mw;           /* Uncontrolled droop steady-state |P_tie| (MW) */
    double agc_nadir_hz;              /* Coordinated tie-line AGC frequency nadir (Hz) */
    double agc_ss_freq_err_hz;        /* Coordinated AGC steady-state |f - 60| (Hz) */
    double agc_ss_ace_pu;             /* Coordinated AGC steady-state |ACE| (p.u.) */
    double agc_ss_tie_mw;             /* Coordinated AGC steady-state |P_tie| (MW) */
    double max_traj_err;              /* Max RK4 trajectory error vs frozen v11 oracle */
    double runtime_ms;                /* Wall-clock multi-area AGC runtime (ms) */
} ns_multiarea_agc_result_t;

/* v5.0.0 symbols (100% preserved) */
NS_GRID_API const char* ns_grid_version(void);
NS_GRID_API int32_t ns_grid_abi_version(void);

NS_GRID_API int32_t ns_grid_solve_ieee30(ns_pf_result_t* out);
NS_GRID_API int32_t ns_grid_solve_rcm_1000(ns_pf_result_t* out);
NS_GRID_API int32_t ns_grid_cpf_margin_ieee30(ns_cpf_result_t* out);
NS_GRID_API int32_t ns_grid_wls_cyber_check_ieee30(double attack_sigma,
                                                   ns_wls_result_t* out);

/* v6.0.0 symbols (100% preserved) */
NS_GRID_API int32_t ns_grid_hvdc_hybrid_ieee30(ns_hvdc_result_t* out);
NS_GRID_API int32_t ns_grid_3phase_rebalance_123(ns_3phase_result_t* out);

/* v7.0.0 symbols (100% preserved) */
NS_GRID_API int32_t ns_grid_modal_pss_kundur(ns_modal_result_t* out);
NS_GRID_API int32_t ns_grid_dlr_opf_ieee30(ns_dlr_opf_result_t* out);

/* v8.0.0 symbols (100% preserved) */
NS_GRID_API int32_t ns_grid_microgrid_bess_100mw(ns_microgrid_bess_result_t* out);
NS_GRID_API int32_t ns_grid_gfm_vsm_stability(ns_gfm_vsm_result_t* out);

/* v9.0.0 symbols (100% preserved) */
NS_GRID_API int32_t ns_grid_harmonic_thd_ieee30(ns_harmonic_thd_result_t* out);
NS_GRID_API int32_t ns_grid_blackstart_restore(int32_t ieee_buses,
                                               ns_blackstart_result_t* out);

/* v10.0.0 symbols (100% preserved) */
NS_GRID_API int32_t ns_grid_lmp_opf_ieee30(ns_lmp_opf_result_t* out);
NS_GRID_API int32_t ns_grid_short_circuit_ieee30(ns_short_circuit_result_t* out);

/* v11.0.0 symbols */
NS_GRID_API int32_t ns_grid_voltage_collapse_cpf_ieee30(
    ns_voltage_collapse_var_result_t* out);
NS_GRID_API int32_t ns_grid_multiarea_agc_bench(
    ns_multiarea_agc_result_t* out);

#ifdef __cplusplus
}
#endif

#endif /* NORTHSTAR_GRID_CABI_H */
