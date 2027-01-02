#pragma once

// ============================================================================
// NorthStar-Grid v11.0.0 — Frozen External Physics Oracle (v21 & v22)
//   Part A (v21): Continuation Power Flow (CPF) / Voltage-Stability Nose Curve
//                 & Optimal Reactive VAR Compensation Margin Uplift
//     - Independently builds exact dense Y_bus via frozen v1 oracle
//     - Verifies exact AC Kirchhoff mismatch < 1e-11 p.u. at EVERY traced
//       loading point lambda_k on both base and VAR-compensated curves
//     - Verifies strictly monotonic loading from lambda = 1.0 up to lambda_max
//     - Independently assembles exact AC PF Jacobian J(theta, V) at base and
//       nose, verifies sharp drop in minimum singular value sigma_min(J) and
//       |det(J)| at the saddle-node bifurcation, plus non-convergence beyond
//       lambda_max + delta
//     - Verifies shunt VAR budget, PQ-only bus legality, base-load overvoltage
//       guard, and >= 15% voltage-collapse margin uplift
//   Part B (v22): Multi-Area Interconnected Tie-Line AGC + Governor Frequency
//                 Restoration (2-Area & 3-Area Coupled Dynamics)
//     - Independently re-integrates coupled swing + turbine-governor + tie-line
//       + integral AGC ODEs via fine-step RK4 (max_traj_err < 1e-9)
//     - Verifies steady-state frequency restoration (|f - 60.0| < 1e-3 Hz),
//       zero steady-state Area Control Error (|ACE| < 1e-3), zero net tie-line
//       sum conservation, and NERC BAL-001 frequency nadir compliance (> 59.5 Hz)
//     - Verifies paired comparison of uncontrolled droop vs coordinated AGC
//
// SHA-256 locked in oracle/ORACLE_V11.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace northstar {

// ============================================================================
// Part A Data Structures: v21 CPF & Reactive VAR Margin Uplift
// ============================================================================

struct CpfCurvePointV11 {
    double lambda = 1.0;
    std::vector<double> V;
    std::vector<double> theta;
};

struct CpfCurveSolutionV11 {
    std::vector<CpfCurvePointV11> points;
    double lambda_max = 1.0;
    double base_load_mw = 0.0;
    double max_load_mw = 0.0;
    double margin_mw = 0.0;
    int weakest_bus = -1;
    double weakest_v_pu = 0.0;
    double sigma_min_base = 0.0;
    double sigma_min_nose = 0.0;
    double det_ratio_nose_over_base = 1.0;
    double max_mismatch_pu = 0.0;
};

struct VarShuntAllocationV11 {
    int bus_id = -1;
    double q_mvar = 0.0;
};

struct VoltageCollapseProblemV11 {
    std::string name;
    Grid grid;
    double max_total_var_mvar = 160.0;
    double max_bus_var_mvar = 60.0;
    double min_margin_uplift_pct = 15.0;
    double max_base_v_pu = 1.08;
};

struct VoltageCollapseSolutionV11 {
    CpfCurveSolutionV11 base_curve;
    std::vector<VarShuntAllocationV11> var_allocations;
    CpfCurveSolutionV11 comp_curve;
    double total_var_mvar = 0.0;
    double margin_uplift_pct = 0.0;
    double runtime_ms = 0.0;
};

struct CpfOracleOptionsV11 {
    double mismatch_tol_pu = 1e-11;
    double beyond_nose_delta = 0.02;
    double mw_tol = 1e-4;
    double v_tol = 1e-6;
    double setpoint_tol = 1e-9;
    double max_sigma_ratio = 0.35;
    double max_det_ratio = 0.25;
    double sigma_report_rel_tol = 1e-4;
    int min_points = 5;
};

struct CpfCurveOracleReportV11 {
    bool valid_finite = false;
    bool monotonic_ok = false;
    bool kirchhoff_ok = false;
    bool jacobian_drop_ok = false;
    bool beyond_collapse_ok = false;
    bool margin_ok = false;
    bool weakest_bus_ok = false;
    bool all_ok = false;

    int num_points = 0;
    int worst_point_idx = -1;
    double max_mismatch_pu = std::numeric_limits<double>::infinity();
    double nose_mismatch_pu = std::numeric_limits<double>::infinity();
    double lambda_max_verified = 0.0;
    double base_load_mw_verified = 0.0;
    double max_load_mw_verified = 0.0;
    double margin_mw_verified = 0.0;
    int weakest_bus_verified = -1;
    double weakest_v_pu_verified = 0.0;
    double sigma_min_base_verified = 0.0;
    double sigma_min_nose_verified = 0.0;
    double sigma_min_ratio = 1.0;
    double det_ratio_verified = 1.0;
    double beyond_test_residual_pu = std::numeric_limits<double>::infinity();
};

struct VoltageCollapseOracleReportV11 {
    bool valid_inputs = false;
    bool var_budget_ok = false;
    bool base_overvoltage_ok = false;
    bool base_curve_ok = false;
    bool comp_curve_ok = false;
    bool uplift_ok = false;
    bool all_ok = false;

    double verified_total_var_mvar = 0.0;
    double verified_margin_uplift_pct = 0.0;
    double max_comp_base_v_pu = 0.0;
    CpfCurveOracleReportV11 base_report;
    CpfCurveOracleReportV11 comp_report;
};

// ============================================================================
// Part B Data Structures: v22 Multi-Area Interconnected Tie-Line AGC
// ============================================================================

struct AgcAreaParamsV11 {
    int id = 0;
    double H_s = 5.0;           // Inertia constant (s) on system base
    double D_pu = 1.0;          // Load damping coefficient (p.u./p.u.-freq)
    double R_pu = 0.05;         // Governor droop (p.u.)
    double T_g_s = 0.20;        // Governor valve time constant (s)
    double T_t_s = 0.50;        // Turbine time constant (s)
    double B_pu = 21.0;         // Frequency bias factor (p.u./p.u.-freq)
    double K_I = 0.35;          // Integral AGC gain (1/s)
    double load_step_pu = 0.0;  // Step load disturbance (p.u. on base_mva)
};

struct MultiAreaAgcSystemV11 {
    std::string name;
    double f0_hz = 60.0;
    double base_mva = 1000.0;
    double t_step_s = 1.0;
    double t_end_s = 60.0;
    bool agc_enabled = true;
    std::vector<AgcAreaParamsV11> areas;
    std::vector<double> T_tie;  // N x N symmetric synchronizing matrix (p.u./rad)
};

struct MultiAreaAgcTrajectoryV11 {
    double dt_sample_s = 0.05;
    std::vector<double> t_s;
    std::vector<std::vector<double>> freq_hz;       // N x M
    std::vector<std::vector<double>> tie_flow_mw;   // N x M (net export MW)
    std::vector<std::vector<double>> ace_pu;        // N x M (ACE_i in p.u.)
    std::vector<std::vector<double>> agc_mw;        // N x M (Delta P_agc_i in MW)
    double reported_min_nadir_hz = 60.0;
    double reported_max_abs_ss_freq_err_hz = 0.0;
    double reported_max_abs_ss_ace_pu = 0.0;
    double reported_max_abs_ss_tie_mw = 0.0;
    double runtime_ms = 0.0;
};

struct MultiAreaAgcOracleReportV11 {
    bool valid_finite = false;
    bool trajectory_ok = false;
    bool metrics_exact_ok = false;
    bool nadir_nerc_ok = false;
    bool ss_freq_restored_ok = false;
    bool ss_ace_zero_ok = false;
    bool tie_conservation_ok = false;
    bool all_ok = false;

    double max_freq_err_hz = std::numeric_limits<double>::infinity();
    double max_ace_err_pu = std::numeric_limits<double>::infinity();
    double max_tie_err_pu = std::numeric_limits<double>::infinity();
    double max_agc_err_pu = std::numeric_limits<double>::infinity();
    double max_traj_err = std::numeric_limits<double>::infinity();
    double max_tie_sum_err_mw = std::numeric_limits<double>::infinity();

    double verified_min_nadir_hz = 0.0;
    double verified_max_abs_ss_freq_err_hz = std::numeric_limits<double>::infinity();
    double verified_max_abs_ss_ace_pu = std::numeric_limits<double>::infinity();
    double verified_max_abs_ss_tie_mw = std::numeric_limits<double>::infinity();
};

struct MultiAreaAgcComparisonReportV11 {
    bool systems_consistent = false;
    bool droop_traj_ok = false;
    bool agc_ok = false;
    bool droop_has_ss_error = false;
    bool all_ok = false;

    MultiAreaAgcOracleReportV11 droop_report;
    MultiAreaAgcOracleReportV11 agc_report;
};

namespace oracle_v11 {

static constexpr double PI = 3.141592653589793238462643383279502884;

namespace detail {

struct DenseLU {
    int m = 0;
    std::vector<double> lu;
    std::vector<int> perm;
    double log_abs_det = -std::numeric_limits<double>::infinity();
    bool ok = false;
};

inline DenseLU factor_dense_lu(int m, const std::vector<double>& A) {
    DenseLU res;
    res.m = m;
    res.lu = A;
    res.perm.resize(m);
    for (int i = 0; i < m; ++i) res.perm[i] = i;
    if (m <= 0) {
        res.log_abs_det = 0.0;
        res.ok = true;
        return res;
    }
    double log_det = 0.0;
    for (int k = 0; k < m; ++k) {
        int piv = k;
        double max_val = std::abs(res.lu[static_cast<size_t>(k) * m + k]);
        for (int i = k + 1; i < m; ++i) {
            const double v = std::abs(res.lu[static_cast<size_t>(i) * m + k]);
            if (v > max_val) {
                max_val = v;
                piv = i;
            }
        }
        if (!std::isfinite(max_val) || max_val < 1e-14) {
            res.ok = false;
            return res;
        }
        if (piv != k) {
            for (int j = 0; j < m; ++j) {
                std::swap(res.lu[static_cast<size_t>(k) * m + j],
                          res.lu[static_cast<size_t>(piv) * m + j]);
            }
            std::swap(res.perm[k], res.perm[piv]);
        }
        const double diag = res.lu[static_cast<size_t>(k) * m + k];
        log_det += std::log(std::abs(diag));
        for (int i = k + 1; i < m; ++i) {
            const double f = res.lu[static_cast<size_t>(i) * m + k] / diag;
            res.lu[static_cast<size_t>(i) * m + k] = f;
            if (f == 0.0) continue;
            for (int j = k + 1; j < m; ++j) {
                res.lu[static_cast<size_t>(i) * m + j] -=
                    f * res.lu[static_cast<size_t>(k) * m + j];
            }
        }
    }
    res.log_abs_det = log_det;
    res.ok = true;
    return res;
}

// Solve J * x = b using P * J = L * U
inline void solve_lu(const DenseLU& lu, const std::vector<double>& b, std::vector<double>& x) {
    const int m = lu.m;
    x.assign(m, 0.0);
    for (int i = 0; i < m; ++i) x[i] = b[lu.perm[i]];
    for (int i = 0; i < m; ++i) {
        double s = x[i];
        for (int j = 0; j < i; ++j) s -= lu.lu[static_cast<size_t>(i) * m + j] * x[j];
        x[i] = s;
    }
    for (int i = m - 1; i >= 0; --i) {
        double s = x[i];
        for (int j = i + 1; j < m; ++j) s -= lu.lu[static_cast<size_t>(i) * m + j] * x[j];
        x[i] = s / lu.lu[static_cast<size_t>(i) * m + i];
    }
}

// Solve J^T * y = b using J^T = U^T * L^T * P
inline void solve_lu_transpose(const DenseLU& lu, const std::vector<double>& b,
                               std::vector<double>& y) {
    const int m = lu.m;
    std::vector<double> w(b);
    // Forward solve U^T * w1 = b
    for (int i = 0; i < m; ++i) {
        double s = w[i];
        for (int j = 0; j < i; ++j) s -= lu.lu[static_cast<size_t>(j) * m + i] * w[j];
        w[i] = s / lu.lu[static_cast<size_t>(i) * m + i];
    }
    // Backward solve L^T * w2 = w1
    for (int i = m - 1; i >= 0; --i) {
        double s = w[i];
        for (int j = i + 1; j < m; ++j) s -= lu.lu[static_cast<size_t>(j) * m + i] * w[j];
        w[i] = s;
    }
    // Apply P^T: y[perm[i]] = w[i]
    y.assign(m, 0.0);
    for (int i = 0; i < m; ++i) y[lu.perm[i]] = w[i];
}

// Compute exact minimum singular value sigma_min(J) and log|det(J)| via inverse iteration on (J^T J)^{-1}
inline bool compute_jacobian_singularity(const Grid& grid,
                                         const std::vector<double>& G,
                                         const std::vector<double>& B,
                                         const std::vector<double>& V,
                                         const std::vector<double>& theta,
                                         double& sigma_min_out,
                                         double& log_abs_det_out) {
    const int n = static_cast<int>(grid.buses.size());
    std::vector<int> p_idx(n, -1), q_idx(n, -1);
    int m = 0;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type != BusType::SLACK) p_idx[i] = m++;
    }
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::PQ) q_idx[i] = m++;
    }
    if (m <= 0) return false;

    std::vector<double> P_calc(n, 0.0), Q_calc(n, 0.0);
    for (int i = 0; i < n; ++i) {
        double pi = 0.0, qi = 0.0;
        const double vi = V[i], ti = theta[i];
        const size_t yrow = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[yrow + j];
            const double bij = B[yrow + j];
            if (gij == 0.0 && bij == 0.0) continue;
            const double dt = ti - theta[j];
            const double c = std::cos(dt), s = std::sin(dt);
            const double vivj = vi * V[j];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }
        P_calc[i] = pi;
        Q_calc[i] = qi;
    }

    std::vector<double> J(static_cast<size_t>(m) * m, 0.0);
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::SLACK) continue;
        const int ri_p = p_idx[i];
        const int ri_q = q_idx[i];
        const double vi = V[i], ti = theta[i];
        const size_t yrow = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[yrow + j];
            const double bij = B[yrow + j];
            if (i == j) {
                J[static_cast<size_t>(ri_p) * m + ri_p] = -Q_calc[i] - bij * vi * vi;
                if (ri_q >= 0) {
                    J[static_cast<size_t>(ri_p) * m + ri_q] = P_calc[i] / vi + gij * vi;
                    J[static_cast<size_t>(ri_q) * m + ri_p] = P_calc[i] - gij * vi * vi;
                    J[static_cast<size_t>(ri_q) * m + ri_q] = Q_calc[i] / vi - bij * vi;
                }
            } else if (gij != 0.0 || bij != 0.0) {
                const double dt = ti - theta[j];
                const double c = std::cos(dt), s = std::sin(dt);
                const double vj = V[j];
                const int cj_p = p_idx[j];
                const int cj_q = q_idx[j];
                if (cj_p >= 0) {
                    J[static_cast<size_t>(ri_p) * m + cj_p] = vi * vj * (gij * s - bij * c);
                    if (ri_q >= 0) {
                        J[static_cast<size_t>(ri_q) * m + cj_p] = -vi * vj * (gij * c + bij * s);
                    }
                }
                if (cj_q >= 0) {
                    J[static_cast<size_t>(ri_p) * m + cj_q] = vi * (gij * c + bij * s);
                    if (ri_q >= 0) {
                        J[static_cast<size_t>(ri_q) * m + cj_q] = vi * (gij * s - bij * c);
                    }
                }
            }
        }
    }

    const DenseLU lu = factor_dense_lu(m, J);
    if (!lu.ok) {
        sigma_min_out = 0.0;
        log_abs_det_out = -std::numeric_limits<double>::infinity();
        return true;
    }
    log_abs_det_out = lu.log_abs_det;

    // Power iteration on (J^T J)^{-1} = J^{-1} J^{-T}
    std::vector<double> v(m, 0.0), y(m, 0.0), z(m, 0.0);
    double nrm = 0.0;
    for (int i = 0; i < m; ++i) {
        v[i] = 1.0 + 0.13 * std::cos(static_cast<double>(i + 1) * 1.7);
        nrm += v[i] * v[i];
    }
    nrm = std::sqrt(nrm);
    for (int i = 0; i < m; ++i) v[i] /= nrm;

    double sigma_min = 0.0;
    for (int it = 0; it < 50; ++it) {
        solve_lu_transpose(lu, v, y);
        solve_lu(lu, y, z);
        double yn = 0.0, zn = 0.0;
        for (int i = 0; i < m; ++i) {
            yn += y[i] * y[i];
            zn += z[i] * z[i];
        }
        yn = std::sqrt(yn);
        zn = std::sqrt(zn);
        if (!std::isfinite(yn) || !std::isfinite(zn) || zn <= 0.0) return false;
        sigma_min = 1.0 / yn;
        for (int i = 0; i < m; ++i) v[i] = z[i] / zn;
    }
    sigma_min_out = sigma_min;
    return std::isfinite(sigma_min_out) && std::isfinite(log_abs_det_out);
}

inline double eval_scaled_kirchhoff_mismatch(const Grid& grid,
                                             const std::vector<double>& G,
                                             const std::vector<double>& B,
                                             const std::vector<double>& Pg_bus_base_mw,
                                             const std::vector<double>& Qg_bus_base_mvar,
                                             double lambda,
                                             const std::vector<double>& V,
                                             const std::vector<double>& theta,
                                             double setpoint_tol,
                                             bool& setpoints_ok) {
    const int n = static_cast<int>(grid.buses.size());
    setpoints_ok = true;
    double max_mis = 0.0;

    for (int i = 0; i < n; ++i) {
        const auto& bus = grid.buses[i];
        if (!std::isfinite(V[i]) || !std::isfinite(theta[i]) || V[i] <= 0.05 || V[i] > 2.5) {
            setpoints_ok = false;
            return std::numeric_limits<double>::infinity();
        }
        if (bus.type == BusType::SLACK) {
            if (std::abs(V[i] - bus.v_init) > setpoint_tol ||
                std::abs(theta[i] - bus.va_init) > setpoint_tol) {
                setpoints_ok = false;
            }
            continue;
        }
        if (bus.type == BusType::PV) {
            if (std::abs(V[i] - bus.v_init) > setpoint_tol) {
                setpoints_ok = false;
            }
        }

        double pi = 0.0, qi = 0.0;
        const double vi = V[i], ti = theta[i];
        const size_t yrow = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[yrow + j];
            const double bij = B[yrow + j];
            if (gij == 0.0 && bij == 0.0) continue;
            const double dt = ti - theta[j];
            const double c = std::cos(dt), s = std::sin(dt);
            const double vivj = vi * V[j];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }

        const double p_spec = lambda * (Pg_bus_base_mw[i] - bus.pd_mw) / grid.base_mva;
        max_mis = std::max(max_mis, std::abs(pi - p_spec));
        if (bus.type == BusType::PQ) {
            const double q_spec = (Qg_bus_base_mvar[i] - lambda * bus.qd_mvar) / grid.base_mva;
            max_mis = std::max(max_mis, std::abs(qi - q_spec));
        }
    }
    return max_mis;
}

// Independent damped NR probe at lambda_test = lambda_max + delta
inline double probe_beyond_collapse_residual(const Grid& grid,
                                             const std::vector<double>& G,
                                             const std::vector<double>& B,
                                             const std::vector<double>& Pg_bus_base_mw,
                                             const std::vector<double>& Qg_bus_base_mvar,
                                             double lambda_test,
                                             std::vector<double> V,
                                             std::vector<double> theta) {
    const int n = static_cast<int>(grid.buses.size());
    std::vector<int> p_idx(n, -1), q_idx(n, -1);
    int m = 0;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type != BusType::SLACK) p_idx[i] = m++;
    }
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::PQ) q_idx[i] = m++;
    }

    double best_mis = std::numeric_limits<double>::infinity();
    for (int iter = 0; iter < 30; ++iter) {
        std::vector<double> P_calc(n, 0.0), Q_calc(n, 0.0);
        for (int i = 0; i < n; ++i) {
            double pi = 0.0, qi = 0.0;
            const double vi = V[i], ti = theta[i];
            const size_t yrow = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[yrow + j];
                const double bij = B[yrow + j];
                if (gij == 0.0 && bij == 0.0) continue;
                const double dt = ti - theta[j];
                const double c = std::cos(dt), s = std::sin(dt);
                const double vivj = vi * V[j];
                pi += vivj * (gij * c + bij * s);
                qi += vivj * (gij * s - bij * c);
            }
            P_calc[i] = pi;
            Q_calc[i] = qi;
        }

        std::vector<double> J(static_cast<size_t>(m) * m, 0.0);
        std::vector<double> rhs(m, 0.0);
        double mis = 0.0;
        for (int i = 0; i < n; ++i) {
            const auto& bus = grid.buses[i];
            if (bus.type == BusType::SLACK) continue;
            const int ri_p = p_idx[i];
            const int ri_q = q_idx[i];
            const double p_spec = lambda_test * (Pg_bus_base_mw[i] - bus.pd_mw) / grid.base_mva;
            rhs[ri_p] = p_spec - P_calc[i];
            mis = std::max(mis, std::abs(rhs[ri_p]));
            if (ri_q >= 0) {
                const double q_spec = (Qg_bus_base_mvar[i] - lambda_test * bus.qd_mvar) / grid.base_mva;
                rhs[ri_q] = q_spec - Q_calc[i];
                mis = std::max(mis, std::abs(rhs[ri_q]));
            }
            const double vi = V[i], ti = theta[i];
            const size_t yrow = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[yrow + j];
                const double bij = B[yrow + j];
                if (i == j) {
                    J[static_cast<size_t>(ri_p) * m + ri_p] = -Q_calc[i] - bij * vi * vi;
                    if (ri_q >= 0) {
                        J[static_cast<size_t>(ri_p) * m + ri_q] = P_calc[i] / vi + gij * vi;
                        J[static_cast<size_t>(ri_q) * m + ri_p] = P_calc[i] - gij * vi * vi;
                        J[static_cast<size_t>(ri_q) * m + ri_q] = Q_calc[i] / vi - bij * vi;
                    }
                } else if (gij != 0.0 || bij != 0.0) {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt), s = std::sin(dt);
                    const double vj = V[j];
                    const int cj_p = p_idx[j];
                    const int cj_q = q_idx[j];
                    if (cj_p >= 0) {
                        J[static_cast<size_t>(ri_p) * m + cj_p] = vi * vj * (gij * s - bij * c);
                        if (ri_q >= 0) J[static_cast<size_t>(ri_q) * m + cj_p] = -vi * vj * (gij * c + bij * s);
                    }
                    if (cj_q >= 0) {
                        J[static_cast<size_t>(ri_p) * m + cj_q] = vi * (gij * c + bij * s);
                        if (ri_q >= 0) J[static_cast<size_t>(ri_q) * m + cj_q] = vi * (gij * s - bij * c);
                    }
                }
            }
        }
        best_mis = std::min(best_mis, mis);
        if (mis < 1e-10) break;

        const DenseLU lu = factor_dense_lu(m, J);
        if (!lu.ok) break;
        std::vector<double> dx;
        solve_lu(lu, rhs, dx);

        double max_step = 0.0;
        for (double d : dx) max_step = std::max(max_step, std::abs(d));
        const double alpha = (max_step > 0.25) ? (0.25 / max_step) : 1.0;
        for (int i = 0; i < n; ++i) {
            if (p_idx[i] >= 0) theta[i] += alpha * dx[p_idx[i]];
            if (q_idx[i] >= 0) V[i] = std::max(0.1, V[i] + alpha * dx[q_idx[i]]);
        }
    }
    return best_mis;
}

} // namespace detail

// ============================================================================
// Part A Verification: v21 CPF Curve & VAR Margin Uplift Oracle
// ============================================================================

inline CpfCurveOracleReportV11 verify_cpf_curve(const Grid& grid,
                                                const CpfCurveSolutionV11& curve,
                                                const CpfOracleOptionsV11& opts = {}) {
    CpfCurveOracleReportV11 rep;
    const int n = static_cast<int>(grid.buses.size());
    const int npts = static_cast<int>(curve.points.size());
    rep.num_points = npts;

    if (n <= 1 || npts < opts.min_points || grid.base_mva <= 0.0) return rep;
    if (!std::isfinite(curve.lambda_max) || !std::isfinite(curve.base_load_mw) ||
        !std::isfinite(curve.max_load_mw) || !std::isfinite(curve.margin_mw) ||
        !std::isfinite(curve.weakest_v_pu) || !std::isfinite(curve.sigma_min_base) ||
        !std::isfinite(curve.sigma_min_nose) || !std::isfinite(curve.det_ratio_nose_over_base)) {
        return rep;
    }
    for (const auto& pt : curve.points) {
        if (!std::isfinite(pt.lambda) ||
            static_cast<int>(pt.V.size()) != n ||
            static_cast<int>(pt.theta.size()) != n) {
            return rep;
        }
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(pt.V[i]) || !std::isfinite(pt.theta[i])) return rep;
        }
    }
    rep.valid_finite = true;

    // 1. Check strict monotonicity from lambda_0 = 1.0 up to lambda_max > 1.0
    bool mono = (std::abs(curve.points.front().lambda - 1.0) <= 1e-9) &&
                (curve.points.back().lambda > 1.05) &&
                (std::abs(curve.points.back().lambda - curve.lambda_max) <= 1e-9);
    for (int k = 1; k < npts; ++k) {
        if (!(curve.points[k].lambda > curve.points[k - 1].lambda + 1e-7)) {
            mono = false;
            break;
        }
    }
    rep.monotonic_ok = mono;
    rep.lambda_max_verified = curve.points.back().lambda;

    // 2. Independently build Y_bus and base bus generation/load totals
    std::vector<double> G, B;
    oracle::build_ybus_dense(grid, G, B);

    std::vector<double> Pg_bus_base_mw(n, 0.0), Qg_bus_base_mvar(n, 0.0);
    for (const auto& g : grid.gens) {
        if (!g.in_service || g.bus < 0 || g.bus >= n) continue;
        Pg_bus_base_mw[g.bus] += g.pg_mw;
        Qg_bus_base_mvar[g.bus] += g.qg_mvar;
    }

    double base_load = 0.0;
    for (const auto& b : grid.buses) base_load += b.pd_mw;
    rep.base_load_mw_verified = base_load;
    rep.max_load_mw_verified = rep.lambda_max_verified * base_load;
    rep.margin_mw_verified = (rep.lambda_max_verified - 1.0) * base_load;

    // 3. Verify exact AC Kirchhoff mismatch < 1e-11 p.u. at EVERY traced point
    double max_mis = 0.0;
    int worst_idx = -1;
    bool all_setpoints_ok = true;
    for (int k = 0; k < npts; ++k) {
        bool sp_ok = true;
        const double mis = detail::eval_scaled_kirchhoff_mismatch(
            grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
            curve.points[k].lambda, curve.points[k].V, curve.points[k].theta,
            opts.setpoint_tol, sp_ok);
        if (!sp_ok) all_setpoints_ok = false;
        if (mis > max_mis) {
            max_mis = mis;
            worst_idx = k;
        }
        if (k == npts - 1) rep.nose_mismatch_pu = mis;
    }
    rep.max_mismatch_pu = max_mis;
    rep.worst_point_idx = worst_idx;
    rep.kirchhoff_ok = all_setpoints_ok && std::isfinite(max_mis) && (max_mis < opts.mismatch_tol_pu);

    // 4. Verify Jacobian minimum singular value & determinant drop at nose
    double sig_base = 0.0, ldet_base = 0.0;
    double sig_nose = 0.0, ldet_nose = 0.0;
    const bool jb_ok = detail::compute_jacobian_singularity(
        grid, G, B, curve.points.front().V, curve.points.front().theta, sig_base, ldet_base);
    const bool jn_ok = detail::compute_jacobian_singularity(
        grid, G, B, curve.points.back().V, curve.points.back().theta, sig_nose, ldet_nose);
    if (jb_ok && jn_ok && sig_base > 0.0) {
        rep.sigma_min_base_verified = sig_base;
        rep.sigma_min_nose_verified = sig_nose;
        rep.sigma_min_ratio = sig_nose / sig_base;
        rep.det_ratio_verified = std::exp(ldet_nose - ldet_base);

        const bool sig_b_match = std::abs(curve.sigma_min_base - sig_base) <=
                                 opts.sigma_report_rel_tol * std::max(1.0, sig_base);
        const bool sig_n_match = std::abs(curve.sigma_min_nose - sig_nose) <=
                                 opts.sigma_report_rel_tol * std::max(1e-3, sig_nose) + 1e-6;
        const bool det_match = std::abs(curve.det_ratio_nose_over_base - rep.det_ratio_verified) <=
                               opts.sigma_report_rel_tol * std::max(1e-3, rep.det_ratio_verified) + 1e-6;

        rep.jacobian_drop_ok = (rep.sigma_min_ratio < opts.max_sigma_ratio) &&
                               (rep.det_ratio_verified < opts.max_det_ratio) &&
                               sig_b_match && sig_n_match && det_match;
    }

    // 5. Verify beyond-collapse at lambda_max + delta
    const double beyond_res = detail::probe_beyond_collapse_residual(
        grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
        rep.lambda_max_verified + opts.beyond_nose_delta,
        curve.points.back().V, curve.points.back().theta);
    rep.beyond_test_residual_pu = beyond_res;
    rep.beyond_collapse_ok = (beyond_res > 1e-4);

    // 6. Verify margin MW & weakest bus
    rep.margin_ok = (std::abs(curve.base_load_mw - rep.base_load_mw_verified) <= opts.mw_tol) &&
                    (std::abs(curve.max_load_mw - rep.max_load_mw_verified) <= opts.mw_tol) &&
                    (std::abs(curve.margin_mw - rep.margin_mw_verified) <= opts.mw_tol) &&
                    (rep.margin_mw_verified > 0.0);

    int wb = 0;
    double wv = curve.points.back().V[0];
    for (int i = 1; i < n; ++i) {
        if (curve.points.back().V[i] < wv) {
            wv = curve.points.back().V[i];
            wb = i;
        }
    }
    rep.weakest_bus_verified = wb;
    rep.weakest_v_pu_verified = wv;
    rep.weakest_bus_ok = (curve.weakest_bus == wb) &&
                         (std::abs(curve.weakest_v_pu - wv) <= opts.v_tol);

    rep.all_ok = rep.valid_finite && rep.monotonic_ok && rep.kirchhoff_ok &&
                 rep.jacobian_drop_ok && rep.beyond_collapse_ok &&
                 rep.margin_ok && rep.weakest_bus_ok;
    return rep;
}

inline VoltageCollapseOracleReportV11 verify_voltage_collapse_var(
    const VoltageCollapseProblemV11& prob,
    const VoltageCollapseSolutionV11& sol,
    const CpfOracleOptionsV11& opts = {}) {
    VoltageCollapseOracleReportV11 rep;
    const int n = static_cast<int>(prob.grid.buses.size());
    if (n <= 1 || prob.max_total_var_mvar <= 0.0 || prob.max_bus_var_mvar <= 0.0 ||
        !std::isfinite(sol.total_var_mvar) || !std::isfinite(sol.margin_uplift_pct)) {
        return rep;
    }
    rep.valid_inputs = true;

    // 1. Verify shunt VAR allocations (valid PQ buses, non-negative, unique, within budget)
    Grid comp_grid = prob.grid;
    std::vector<bool> seen(n, false);
    double sum_var = 0.0;
    bool var_ok = !sol.var_allocations.empty();
    for (const auto& a : sol.var_allocations) {
        if (a.bus_id < 0 || a.bus_id >= n || seen[a.bus_id] ||
            !std::isfinite(a.q_mvar) || a.q_mvar < 0.0 ||
            a.q_mvar > prob.max_bus_var_mvar + 1e-9 ||
            prob.grid.buses[a.bus_id].type != BusType::PQ) {
            var_ok = false;
            break;
        }
        seen[a.bus_id] = true;
        sum_var += a.q_mvar;
        comp_grid.buses[a.bus_id].bs_mvar += a.q_mvar;
    }
    rep.verified_total_var_mvar = sum_var;
    if (sum_var > prob.max_total_var_mvar + 1e-9 ||
        std::abs(sum_var - sol.total_var_mvar) > 1e-6) {
        var_ok = false;
    }
    rep.var_budget_ok = var_ok;

    // 2. Independently verify base & compensated CPF curves
    rep.base_report = verify_cpf_curve(prob.grid, sol.base_curve, opts);
    rep.comp_report = verify_cpf_curve(comp_grid, sol.comp_curve, opts);
    rep.base_curve_ok = rep.base_report.all_ok;
    rep.comp_curve_ok = rep.comp_report.all_ok;

    // 3. Base-load overvoltage guard on compensated grid (at lambda = 1.0)
    if (!sol.comp_curve.points.empty()) {
        double max_v = 0.0;
        for (double v : sol.comp_curve.points.front().V) max_v = std::max(max_v, v);
        rep.max_comp_base_v_pu = max_v;
        rep.base_overvoltage_ok = (max_v <= prob.max_base_v_pu + 1e-6);
    }

    // 4. Verify voltage-collapse margin uplift >= min_margin_uplift_pct (15%)
    if (rep.base_report.margin_mw_verified > 0.0) {
        rep.verified_margin_uplift_pct =
            100.0 * (rep.comp_report.margin_mw_verified - rep.base_report.margin_mw_verified) /
            rep.base_report.margin_mw_verified;
        rep.uplift_ok = (rep.verified_margin_uplift_pct >= prob.min_margin_uplift_pct - 1e-9) &&
                        (std::abs(sol.margin_uplift_pct - rep.verified_margin_uplift_pct) <= 1e-5);
    }

    rep.all_ok = rep.valid_inputs && rep.var_budget_ok && rep.base_overvoltage_ok &&
                 rep.base_curve_ok && rep.comp_curve_ok && rep.uplift_ok;
    return rep;
}

// ============================================================================
// Part B Verification: v22 Multi-Area Interconnected Tie-Line AGC ODE Oracle
// ============================================================================

// State layout for N areas (size 5 * N):
//   y[5*i + 0] = delta_i   (rad)   : rotor phase angle deviation
//   y[5*i + 1] = df_i      (Hz)    : frequency deviation (f_i - f0)
//   y[5*i + 2] = dP_g_i    (p.u.)  : governor valve position deviation
//   y[5*i + 3] = dP_m_i    (p.u.)  : turbine mechanical power deviation
//   y[5*i + 4] = dP_agc_i  (p.u.)  : secondary AGC integral control signal
inline void eval_multiarea_agc_rhs(const MultiAreaAgcSystemV11& sys,
                                   const std::vector<double>& y,
                                   bool stepped,
                                   std::vector<double>& dy) {
    const int N = static_cast<int>(sys.areas.size());
    dy.assign(static_cast<size_t>(5) * N, 0.0);
    const double f0 = sys.f0_hz;

    for (int i = 0; i < N; ++i) {
        const auto& a = sys.areas[i];
        const double delta_i = y[5 * i + 0];
        const double df_i    = y[5 * i + 1];
        const double dPg_i   = y[5 * i + 2];
        const double dPm_i   = y[5 * i + 3];
        const double dPagc_i = y[5 * i + 4];

        double p_tie_i = 0.0;
        for (int j = 0; j < N; ++j) {
            if (j == i) continue;
            const double tij = sys.T_tie[static_cast<size_t>(i) * N + j];
            p_tie_i += tij * (delta_i - y[5 * j + 0]);
        }

        const double p_load_i = stepped ? a.load_step_pu : 0.0;
        const double ace_i = a.B_pu * (df_i / f0) + p_tie_i;

        dy[5 * i + 0] = 2.0 * PI * df_i;
        dy[5 * i + 1] = (f0 / (2.0 * a.H_s)) * (dPm_i - p_load_i - a.D_pu * (df_i / f0) - p_tie_i);
        dy[5 * i + 2] = (dPagc_i - (df_i / f0) / a.R_pu - dPg_i) / a.T_g_s;
        dy[5 * i + 3] = (dPg_i - dPm_i) / a.T_t_s;
        dy[5 * i + 4] = sys.agc_enabled ? (-a.K_I * ace_i) : 0.0;
    }
}

inline MultiAreaAgcOracleReportV11 verify_multiarea_agc_trajectory(
    const MultiAreaAgcSystemV11& sys,
    const MultiAreaAgcTrajectoryV11& traj) {
    MultiAreaAgcOracleReportV11 rep;
    const int N = static_cast<int>(sys.areas.size());
    if (N < 2 || sys.f0_hz <= 0.0 || sys.base_mva <= 0.0 ||
        sys.t_end_s <= 0.0 || sys.t_step_s < 0.0 || sys.t_step_s >= sys.t_end_s ||
        traj.dt_sample_s <= 0.0 ||
        static_cast<int>(sys.T_tie.size()) != N * N) {
        return rep;
    }
    for (int i = 0; i < N; ++i) {
        const auto& a = sys.areas[i];
        if (a.H_s <= 0.0 || a.D_pu < 0.0 || a.R_pu <= 0.0 ||
            a.T_g_s <= 0.0 || a.T_t_s <= 0.0 || a.B_pu <= 0.0 || a.K_I < 0.0) {
            return rep;
        }
        if (std::abs(sys.T_tie[static_cast<size_t>(i) * N + i]) > 1e-12) return rep;
        for (int j = i + 1; j < N; ++j) {
            const double tij = sys.T_tie[static_cast<size_t>(i) * N + j];
            const double tji = sys.T_tie[static_cast<size_t>(j) * N + i];
            if (tij < 0.0 || std::abs(tij - tji) > 1e-12) return rep;
        }
    }

    const int expected_pts = static_cast<int>(std::llround(sys.t_end_s / traj.dt_sample_s)) + 1;
    if (expected_pts < 10 ||
        static_cast<int>(traj.t_s.size()) != expected_pts ||
        static_cast<int>(traj.freq_hz.size()) != N ||
        static_cast<int>(traj.tie_flow_mw.size()) != N ||
        static_cast<int>(traj.ace_pu.size()) != N ||
        static_cast<int>(traj.agc_mw.size()) != N) {
        return rep;
    }
    for (int i = 0; i < N; ++i) {
        if (static_cast<int>(traj.freq_hz[i].size()) != expected_pts ||
            static_cast<int>(traj.tie_flow_mw[i].size()) != expected_pts ||
            static_cast<int>(traj.ace_pu[i].size()) != expected_pts ||
            static_cast<int>(traj.agc_mw[i].size()) != expected_pts) {
            return rep;
        }
    }
    if (!std::isfinite(traj.reported_min_nadir_hz) ||
        !std::isfinite(traj.reported_max_abs_ss_freq_err_hz) ||
        !std::isfinite(traj.reported_max_abs_ss_ace_pu) ||
        !std::isfinite(traj.reported_max_abs_ss_tie_mw)) {
        return rep;
    }
    for (int k = 0; k < expected_pts; ++k) {
        if (!std::isfinite(traj.t_s[k])) return rep;
        for (int i = 0; i < N; ++i) {
            if (!std::isfinite(traj.freq_hz[i][k]) ||
                !std::isfinite(traj.tie_flow_mw[i][k]) ||
                !std::isfinite(traj.ace_pu[i][k]) ||
                !std::isfinite(traj.agc_mw[i][k])) {
                return rep;
            }
        }
    }
    rep.valid_finite = true;

    // Independent fine-step RK4 reference integration (h <= 0.001 s)
    const int substeps = std::max(10, static_cast<int>(std::ceil(traj.dt_sample_s / 0.001)));
    const double h = traj.dt_sample_s / static_cast<double>(substeps);
    const int dim = 5 * N;

    std::vector<double> y(dim, 0.0), k1(dim), k2(dim), k3(dim), k4(dim), yt(dim);

    double max_f_err = 0.0;
    double max_ace_err = 0.0;
    double max_tie_err_pu = 0.0;
    double max_agc_err_pu = 0.0;
    double max_tie_sum_mw = 0.0;
    double ref_min_nadir = std::numeric_limits<double>::infinity();

    auto compare_sample = [&](int idx, double t_now) {
        if (std::abs(traj.t_s[idx] - t_now) > 1e-9) {
            max_f_err = std::max(max_f_err, 1.0);
        }
        double tie_sum_mw = 0.0;
        for (int i = 0; i < N; ++i) {
            const double df_i = y[5 * i + 1];
            const double f_i = sys.f0_hz + df_i;
            double p_tie_pu = 0.0;
            for (int j = 0; j < N; ++j) {
                if (j == i) continue;
                p_tie_pu += sys.T_tie[static_cast<size_t>(i) * N + j] *
                            (y[5 * i + 0] - y[5 * j + 0]);
            }
            const double ace_i = sys.areas[i].B_pu * (df_i / sys.f0_hz) + p_tie_pu;
            const double agc_pu = y[5 * i + 4];

            ref_min_nadir = std::min(ref_min_nadir, f_i);
            max_f_err = std::max(max_f_err, std::abs(traj.freq_hz[i][idx] - f_i));
            max_tie_err_pu = std::max(
                max_tie_err_pu,
                std::abs(traj.tie_flow_mw[i][idx] / sys.base_mva - p_tie_pu));
            max_ace_err = std::max(max_ace_err, std::abs(traj.ace_pu[i][idx] - ace_i));
            max_agc_err_pu = std::max(
                max_agc_err_pu,
                std::abs(traj.agc_mw[i][idx] / sys.base_mva - agc_pu));
            tie_sum_mw += traj.tie_flow_mw[i][idx];
        }
        max_tie_sum_mw = std::max(max_tie_sum_mw, std::abs(tie_sum_mw));
    };

    compare_sample(0, 0.0);
    for (int step = 0; step < expected_pts - 1; ++step) {
        const double t0 = static_cast<double>(step) * traj.dt_sample_s;
        for (int s = 0; s < substeps; ++s) {
            const double ts = t0 + static_cast<double>(s) * h;
            const bool stepped = (ts >= sys.t_step_s - 1e-12);

            eval_multiarea_agc_rhs(sys, y, stepped, k1);
            for (int d = 0; d < dim; ++d) yt[d] = y[d] + 0.5 * h * k1[d];
            eval_multiarea_agc_rhs(sys, yt, stepped, k2);
            for (int d = 0; d < dim; ++d) yt[d] = y[d] + 0.5 * h * k2[d];
            eval_multiarea_agc_rhs(sys, yt, stepped, k3);
            for (int d = 0; d < dim; ++d) yt[d] = y[d] + h * k3[d];
            eval_multiarea_agc_rhs(sys, yt, stepped, k4);
            for (int d = 0; d < dim; ++d) {
                y[d] += (h / 6.0) * (k1[d] + 2.0 * k2[d] + 2.0 * k3[d] + k4[d]);
            }
        }
        compare_sample(step + 1, static_cast<double>(step + 1) * traj.dt_sample_s);
    }

    // Compute verified steady-state metrics at t = t_end
    double ss_f_err = 0.0;
    double ss_ace = 0.0;
    double ss_tie_mw = 0.0;
    for (int i = 0; i < N; ++i) {
        const double df_i = y[5 * i + 1];
        double p_tie_pu = 0.0;
        for (int j = 0; j < N; ++j) {
            if (j == i) continue;
            p_tie_pu += sys.T_tie[static_cast<size_t>(i) * N + j] *
                        (y[5 * i + 0] - y[5 * j + 0]);
        }
        const double ace_i = sys.areas[i].B_pu * (df_i / sys.f0_hz) + p_tie_pu;
        ss_f_err = std::max(ss_f_err, std::abs(df_i));
        ss_ace = std::max(ss_ace, std::abs(ace_i));
        ss_tie_mw = std::max(ss_tie_mw, std::abs(p_tie_pu * sys.base_mva));
    }

    rep.max_freq_err_hz = max_f_err;
    rep.max_ace_err_pu = max_ace_err;
    rep.max_tie_err_pu = max_tie_err_pu;
    rep.max_agc_err_pu = max_agc_err_pu;
    rep.max_traj_err = std::max({max_f_err, max_ace_err, max_tie_err_pu, max_agc_err_pu});
    rep.max_tie_sum_err_mw = max_tie_sum_mw;

    rep.verified_min_nadir_hz = ref_min_nadir;
    rep.verified_max_abs_ss_freq_err_hz = ss_f_err;
    rep.verified_max_abs_ss_ace_pu = ss_ace;
    rep.verified_max_abs_ss_tie_mw = ss_tie_mw;

    rep.trajectory_ok = (rep.max_traj_err < 1e-9);
    rep.tie_conservation_ok = (rep.max_tie_sum_err_mw < 1e-9);
    rep.metrics_exact_ok =
        (std::abs(traj.reported_min_nadir_hz - ref_min_nadir) < 1e-8) &&
        (std::abs(traj.reported_max_abs_ss_freq_err_hz - ss_f_err) < 1e-8) &&
        (std::abs(traj.reported_max_abs_ss_ace_pu - ss_ace) < 1e-8) &&
        (std::abs(traj.reported_max_abs_ss_tie_mw - ss_tie_mw) < 1e-6);

    rep.nadir_nerc_ok = (ref_min_nadir > 59.5);
    rep.ss_freq_restored_ok = sys.agc_enabled ? (ss_f_err < 1e-3) : true;
    rep.ss_ace_zero_ok = sys.agc_enabled ? (ss_ace < 1e-3) : true;

    rep.all_ok = rep.valid_finite && rep.trajectory_ok && rep.metrics_exact_ok &&
                 rep.tie_conservation_ok &&
                 (!sys.agc_enabled || (rep.nadir_nerc_ok && rep.ss_freq_restored_ok && rep.ss_ace_zero_ok));
    return rep;
}

inline MultiAreaAgcComparisonReportV11 verify_multiarea_agc_comparison(
    const MultiAreaAgcSystemV11& sys_droop,
    const MultiAreaAgcTrajectoryV11& traj_droop,
    const MultiAreaAgcSystemV11& sys_agc,
    const MultiAreaAgcTrajectoryV11& traj_agc) {
    MultiAreaAgcComparisonReportV11 rep;

    bool consistent = (!sys_droop.agc_enabled && sys_agc.agc_enabled) &&
                      (sys_droop.areas.size() == sys_agc.areas.size()) &&
                      (sys_droop.T_tie.size() == sys_agc.T_tie.size()) &&
                      (std::abs(sys_droop.f0_hz - sys_agc.f0_hz) < 1e-12) &&
                      (std::abs(sys_droop.base_mva - sys_agc.base_mva) < 1e-12) &&
                      (std::abs(sys_droop.t_step_s - sys_agc.t_step_s) < 1e-12) &&
                      (std::abs(sys_droop.t_end_s - sys_agc.t_end_s) < 1e-12);
    if (consistent) {
        for (size_t i = 0; i < sys_droop.areas.size(); ++i) {
            const auto& a = sys_droop.areas[i];
            const auto& b = sys_agc.areas[i];
            if (std::abs(a.H_s - b.H_s) > 1e-12 ||
                std::abs(a.D_pu - b.D_pu) > 1e-12 ||
                std::abs(a.R_pu - b.R_pu) > 1e-12 ||
                std::abs(a.T_g_s - b.T_g_s) > 1e-12 ||
                std::abs(a.T_t_s - b.T_t_s) > 1e-12 ||
                std::abs(a.load_step_pu - b.load_step_pu) > 1e-12) {
                consistent = false;
                break;
            }
        }
        for (size_t k = 0; k < sys_droop.T_tie.size(); ++k) {
            if (std::abs(sys_droop.T_tie[k] - sys_agc.T_tie[k]) > 1e-12) {
                consistent = false;
                break;
            }
        }
    }
    rep.systems_consistent = consistent;

    rep.droop_report = verify_multiarea_agc_trajectory(sys_droop, traj_droop);
    rep.agc_report = verify_multiarea_agc_trajectory(sys_agc, traj_agc);

    rep.droop_traj_ok = rep.droop_report.all_ok;
    rep.agc_ok = rep.agc_report.all_ok && rep.agc_report.nadir_nerc_ok &&
                 rep.agc_report.ss_freq_restored_ok && rep.agc_report.ss_ace_zero_ok;
    rep.droop_has_ss_error = (rep.droop_report.verified_max_abs_ss_freq_err_hz >= 0.05);

    rep.all_ok = rep.systems_consistent && rep.droop_traj_ok && rep.agc_ok && rep.droop_has_ss_error;
    return rep;
}

} // namespace oracle_v11
} // namespace northstar
