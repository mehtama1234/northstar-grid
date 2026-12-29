#ifndef NORTHSTAR_GRID_CABI_H
#define NORTHSTAR_GRID_CABI_H

/* ============================================================================
 * NorthStar-Grid v5.0.0 — Stable C ABI Header (libnorthstar_grid.so)
 * Pure C99/C11 interface for Python ctypes, Rust FFI, Go cgo, Julia, C#.
 * Every solver entrypoint independently verifies its output against the
 * frozen external FP64 physics oracles (v1, v4, v5) before returning.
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

#define NS_GRID_ABI_VERSION 5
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

NS_GRID_API const char* ns_grid_version(void);
NS_GRID_API int32_t ns_grid_abi_version(void);

NS_GRID_API int32_t ns_grid_solve_ieee30(ns_pf_result_t* out);
NS_GRID_API int32_t ns_grid_solve_rcm_1000(ns_pf_result_t* out);
NS_GRID_API int32_t ns_grid_cpf_margin_ieee30(ns_cpf_result_t* out);
NS_GRID_API int32_t ns_grid_wls_cyber_check_ieee30(double attack_sigma,
                                                   ns_wls_result_t* out);

#ifdef __cplusplus
}
#endif

#endif /* NORTHSTAR_GRID_CABI_H */
