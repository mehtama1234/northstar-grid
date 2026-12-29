#pragma once

// ============================================================================
// NorthStar-Grid v4.0.0 — Frozen External Physics, State-Estimation & OTS Oracle
// Independent verifier for:
//   1. AC Weighted Least Squares (WLS) State Estimation & Bad-Data Cyber-Attack:
//      - Independently builds exact Y_bus via frozen v1 oracle::build_ybus_dense
//      - Evaluates exact nonlinear measurement vector h(x) (SCADA V, P/Q inj,
//        P/Q branch flows + PMU synchrophasor angles)
//      - Computes exact residual r = z - h(x), objective J(x) = sum((r_i/sigma_i)^2)
//      - Computes exact analytical Jacobian H(x) and normal-equation gradient
//        ||H^T R^-1 r||_inf < 1e-6 (stationarity verification)
//      - Verifies Chi-Square bad-data attack detection, exact meter localization
//        (100% precision & recall against ground-truth spoofed indices), and
//        clean post-removal state re-estimation
//   2. Optimal Transmission Switching (OTS) Verifier:
//      - Verifies opened branch indices are valid, distinct, and in-service
//      - Independently verifies graph connectivity (0 isolated buses/loads)
//      - Verifies both baseline (all-lines-closed) and switched topologies via
//        frozen v1 oracle::verify (Kirchhoff < 1e-8 p.u., voltage, gen & thermal)
//      - Verifies strictly lower generation cost than all-lines-closed baseline
//
// SHA-256 locked in oracle/ORACLE_V4.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>
#include <string>
#include <vector>

namespace northstar {

// ----------------------------------------------------------------------------
// 1. AC WLS State Estimation & Bad-Data Cyber-Attack Data Structures
// ----------------------------------------------------------------------------

enum class MeasType : int {
    V_MAG = 0,       // Bus voltage magnitude V_i (p.u.)
    THETA_PMU = 1,   // PMU bus phase angle theta_i (rad)
    P_INJ = 2,       // Bus active power injection P_i (p.u.)
    Q_INJ = 3,       // Bus reactive power injection Q_i (p.u.)
    P_FLOW_FROM = 4, // Branch active power flow P_ft leaving 'from' bus (p.u.)
    Q_FLOW_FROM = 5, // Branch reactive power flow Q_ft leaving 'from' bus (p.u.)
    P_FLOW_TO = 6,   // Branch active power flow P_tf leaving 'to' bus (p.u.)
    Q_FLOW_TO = 7    // Branch reactive power flow Q_tf leaving 'to' bus (p.u.)
};

struct Measurement {
    MeasType type = MeasType::V_MAG;
    int index = 0;        // Bus index (for V/THETA/P_INJ/Q_INJ) or Branch index (for flows)
    double z = 0.0;       // Measured value (p.u. or rad)
    double sigma = 0.01;  // Measurement standard deviation (> 0); R_ii = sigma^2
    bool active = true;   // Whether measurement is included in WLS estimation
};

struct WLSEstimate {
    std::vector<double> V_hat;      // Estimated bus voltage magnitudes (p.u.)
    std::vector<double> theta_hat;  // Estimated bus voltage angles (rad)
    double reported_J = -1.0;       // Optional solver-reported J(x); verified if >= 0
    bool converged = false;
    int iterations = 0;
};

struct WLSOracleOptions {
    double stationarity_tol = 1e-6;  // ||H^T R^-1 r||_inf < 1e-6
    double j_rel_tol = 1e-5;         // Relative/abs tolerance on reported_J vs exact J(x)
    double slack_ang_tol = 1e-9;     // Tolerance on slack bus reference angle
    double chi2_threshold = -1.0;    // If > 0, check J(x) against chi2_threshold
    bool expect_clean_chi2 = true;   // If chi2_threshold > 0: true => J <= thr, false => J > thr
    double max_v_err_tol = -1.0;     // If > 0 and true_V supplied, enforce max|V_hat - V_true| < tol
    std::vector<double> true_V;      // Optional ground-truth V for accuracy check
    std::vector<double> true_theta;  // Optional ground-truth theta for accuracy check
};

struct WLSOracleReport {
    bool valid_inputs = false;
    bool stationarity_ok = false;
    bool objective_ok = false;
    bool chi2_ok = false;
    bool accuracy_ok = false;
    bool all_ok = false;

    int n_states = 0;
    int n_active_meas = 0;
    int dof = 0;

    double J_calc = std::numeric_limits<double>::infinity();
    double grad_inf_norm = std::numeric_limits<double>::infinity();
    double max_abs_residual = std::numeric_limits<double>::infinity();
    double max_weighted_residual = std::numeric_limits<double>::infinity();
    double max_v_err_pu = 0.0;
    double max_theta_err_rad = 0.0;

    std::vector<double> h_calc;
    std::vector<double> residuals;
};

struct BadDataDefenseResult {
    WLSEstimate pre_estimate;                 // WLS estimate on raw (possibly attacked) measurements
    WLSEstimate post_estimate;                // WLS estimate after removing identified bad meters
    bool attack_detected = false;             // Chi-square bad-data alarm flag
    std::vector<int> identified_bad_indices;  // Measurement indices flagged & removed
    double chi2_threshold_pre = 0.0;          // Chi-square threshold before removal
    double chi2_threshold_post = 0.0;         // Chi-square threshold after removal
    double max_norm_residual_pre = 0.0;       // Largest normalized residual |r_N| before removal
    double max_norm_residual_post = 0.0;      // Largest normalized residual |r_N| after removal
};

struct BadDataOracleOptions {
    double stationarity_tol = 1e-6;
    double j_rel_tol = 1e-5;
    double max_v_err_tol = 5e-3;     // Post-removal state accuracy bound (p.u.)
    std::vector<double> true_V;      // Optional ground-truth V
    std::vector<double> true_theta;  // Optional ground-truth theta
};

struct BadDataOracleReport {
    bool valid_inputs = false;
    bool pre_wls_ok = false;
    bool detection_ok = false;
    bool localization_ok = false;
    bool post_wls_ok = false;
    bool post_chi2_clean = false;
    bool accuracy_ok = false;
    bool all_ok = false;

    double J_pre = std::numeric_limits<double>::infinity();
    double J_post = std::numeric_limits<double>::infinity();
    double grad_inf_pre = std::numeric_limits<double>::infinity();
    double grad_inf_post = std::numeric_limits<double>::infinity();
    double max_v_err_post_pu = 0.0;
    double max_theta_err_post_rad = 0.0;
    int true_positives = 0;
    int false_positives = 0;
    int false_negatives = 0;
};

// ----------------------------------------------------------------------------
// 2. Optimal Transmission Switching (OTS) Data Structures
// ----------------------------------------------------------------------------

struct OTSCandidate {
    std::vector<int> opened_branches;   // 0-based branch indices opened (in_service = false)
    std::vector<double> switched_pg_mw; // Optional generator active dispatch on switched grid
    std::vector<double> switched_vg_pu; // Optional generator voltage setpoints on switched grid
    PowerFlowSolution switched_sol;     // AC power flow solution on switched topology
    double reported_savings_pct = -1.0; // Optional solver-reported savings %; verified if >= 0
};

struct OTSOracleOptions {
    double mismatch_tol_pu = 1e-8;
    double v_tol_pu = 1e-6;
    double gen_tol_mw = 1e-4;
    double thermal_tol_mva = 1e-4;
    double min_cost_improvement_usd = 1e-3; // Must strictly lower cost vs all-lines-closed baseline
    double min_savings_pct = 0.0;           // Optional minimum % savings floor
    double savings_report_tol_pct = 1e-2;   // Tolerance on reported_savings_pct if supplied
    bool require_at_least_one_open = true;
    bool enforce_voltage_bounds = true;
    bool enforce_gen_bounds = true;
    bool enforce_thermal_limits = true;
};

struct OTSOracleReport {
    bool valid_inputs = false;
    bool topology_connected = false;
    bool base_pf_ok = false;
    bool switched_pf_ok = false;
    bool cost_strictly_lower = false;
    bool savings_ok = false;
    bool all_ok = false;

    int opened_count = 0;
    int isolated_buses = 0;
    int isolated_load_buses = 0;

    double base_cost_per_hr = 0.0;
    double switched_cost_per_hr = 0.0;
    double cost_savings_per_hr = 0.0;
    double cost_savings_pct = 0.0;

    double base_max_loading_pct = 0.0;
    double switched_max_loading_pct = 0.0;
    double switched_max_mismatch_pu = std::numeric_limits<double>::infinity();

    OracleReport base_pf_report;
    OracleReport switched_pf_report;
};

namespace oracle_v4 {

// Wilson-Hilferty chi-square upper quantile (99% confidence, alpha = 0.01)
inline double chi2_threshold_99(int dof) {
    if (dof <= 0) return 0.0;
    const double k = static_cast<double>(dof);
    const double z99 = 2.3263478740408408; // Phi^-1(0.99)
    const double c = 2.0 / (9.0 * k);
    const double t = 1.0 - c + z99 * std::sqrt(c);
    return k * t * t * t;
}

// Helper: branch admittance parameters matching frozen v1 ac_powerflow_oracle.hpp
struct BranchYParams {
    double gff = 0.0, bff = 0.0;
    double gft = 0.0, bft = 0.0;
    double gtf = 0.0, btf = 0.0;
    double gtt = 0.0, btt = 0.0;
};

inline BranchYParams compute_branch_y(const Branch& br) {
    const std::complex<double> z(br.r, br.x);
    const std::complex<double> ys = std::complex<double>(1.0, 0.0) / z;
    const std::complex<double> ysh(0.0, 0.5 * br.b);
    const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
    const std::complex<double> a = std::polar(tap_mag, br.shift_rad);
    const double a2 = tap_mag * tap_mag;

    const std::complex<double> yff = (ys + ysh) / a2;
    const std::complex<double> yft = -ys / std::conj(a);
    const std::complex<double> ytf = -ys / a;
    const std::complex<double> ytt = ys + ysh;

    BranchYParams p;
    p.gff = yff.real(); p.bff = yff.imag();
    p.gft = yft.real(); p.bft = yft.imag();
    p.gtf = ytf.real(); p.btf = ytf.imag();
    p.gtt = ytt.real(); p.btt = ytt.imag();
    return p;
}

// ----------------------------------------------------------------------------
// 1. Verify AC WLS State Estimation Solution Independently
// ----------------------------------------------------------------------------
inline WLSOracleReport verify_wls_state(const Grid& grid,
                                        const std::vector<Measurement>& meas,
                                        const WLSEstimate& est,
                                        const WLSOracleOptions& opts = WLSOracleOptions{}) {
    WLSOracleReport rep;
    const int n = static_cast<int>(grid.buses.size());
    const int nl = static_cast<int>(grid.branches.size());
    const int m = static_cast<int>(meas.size());

    if (n == 0 || m == 0 ||
        static_cast<int>(est.V_hat.size()) != n ||
        static_cast<int>(est.theta_hat.size()) != n) {
        return rep;
    }

    int slack_bus = -1;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::SLACK) {
            slack_bus = i;
            break;
        }
    }
    if (slack_bus < 0) return rep;

    // Finite and positivity checks on state estimate
    for (int i = 0; i < n; ++i) {
        if (!std::isfinite(est.V_hat[i]) || !std::isfinite(est.theta_hat[i]) ||
            est.V_hat[i] <= 0.0) {
            return rep;
        }
    }
    if (std::abs(est.theta_hat[slack_bus] - grid.buses[slack_bus].va_init) > opts.slack_ang_tol) {
        return rep;
    }

    // Validate all measurements
    int active_cnt = 0;
    for (int k = 0; k < m; ++k) {
        const auto& mk = meas[k];
        if (!std::isfinite(mk.z) || !std::isfinite(mk.sigma) || mk.sigma <= 0.0) {
            return rep;
        }
        if (mk.type == MeasType::V_MAG || mk.type == MeasType::THETA_PMU ||
            mk.type == MeasType::P_INJ || mk.type == MeasType::Q_INJ) {
            if (mk.index < 0 || mk.index >= n) return rep;
        } else {
            if (mk.index < 0 || mk.index >= nl) return rep;
        }
        if (mk.active) active_cnt++;
    }
    if (active_cnt == 0) return rep;
    rep.valid_inputs = true;

    // State indexing: theta for all i != slack_bus (n - 1), V for all i = 0..n-1 (n)
    const int nx = 2 * n - 1;
    rep.n_states = nx;
    rep.n_active_meas = active_cnt;
    rep.dof = active_cnt - nx;

    std::vector<int> th_idx(n, -1);
    int cur = 0;
    for (int i = 0; i < n; ++i) {
        if (i != slack_bus) th_idx[i] = cur++;
    }
    const int v_offset = n - 1;

    // Independently construct dense Y_bus using frozen v1 oracle
    std::vector<double> G, B;
    oracle::build_ybus_dense(grid, G, B);

    // Precompute exact P_calc, Q_calc at (V_hat, theta_hat)
    std::vector<double> P_calc(n, 0.0), Q_calc(n, 0.0);
    for (int i = 0; i < n; ++i) {
        double pi = 0.0, qi = 0.0;
        const double vi = est.V_hat[i];
        const double ti = est.theta_hat[i];
        const size_t row = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[row + j];
            const double bij = B[row + j];
            if (gij == 0.0 && bij == 0.0) continue;
            const double dt = ti - est.theta_hat[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vivj = vi * est.V_hat[j];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }
        P_calc[i] = pi;
        Q_calc[i] = qi;
    }

    // Evaluate exact h(x), residuals r = z - h(x), J(x), and gradient g = H^T R^-1 r
    rep.h_calc.assign(m, 0.0);
    rep.residuals.assign(m, 0.0);
    std::vector<double> grad(nx, 0.0);

    double J_sum = 0.0;
    double max_abs_r = 0.0;
    double max_w_r = 0.0;

    for (int k = 0; k < m; ++k) {
        const auto& mk = meas[k];
        double hk = 0.0;

        if (mk.type == MeasType::V_MAG) {
            hk = est.V_hat[mk.index];
        } else if (mk.type == MeasType::THETA_PMU) {
            hk = est.theta_hat[mk.index];
        } else if (mk.type == MeasType::P_INJ) {
            hk = P_calc[mk.index];
        } else if (mk.type == MeasType::Q_INJ) {
            hk = Q_calc[mk.index];
        } else {
            const auto& br = grid.branches[mk.index];
            if (br.in_service) {
                const auto yp = compute_branch_y(br);
                const int f = br.from;
                const int t = br.to;
                const double vf = est.V_hat[f];
                const double vt = est.V_hat[t];
                const double dt = est.theta_hat[f] - est.theta_hat[t];
                const double c = std::cos(dt);
                const double s = std::sin(dt);
                if (mk.type == MeasType::P_FLOW_FROM) {
                    hk = vf * vf * yp.gff + vf * vt * (yp.gft * c + yp.bft * s);
                } else if (mk.type == MeasType::Q_FLOW_FROM) {
                    hk = -vf * vf * yp.bff + vf * vt * (yp.gft * s - yp.bft * c);
                } else if (mk.type == MeasType::P_FLOW_TO) {
                    // dt_tf = -dt => cos(dt_tf)=c, sin(dt_tf)=-s
                    hk = vt * vt * yp.gtt + vt * vf * (yp.gtf * c - yp.btf * s);
                } else if (mk.type == MeasType::Q_FLOW_TO) {
                    hk = -vt * vt * yp.btt + vt * vf * (-yp.gtf * s - yp.btf * c);
                }
            }
        }

        const double rk = mk.z - hk;
        rep.h_calc[k] = hk;
        rep.residuals[k] = rk;

        if (!mk.active) continue;

        const double inv_sig = 1.0 / mk.sigma;
        const double wr = rk * inv_sig;
        const double w_rk = rk * inv_sig * inv_sig; // R^-1 * r_k
        J_sum += wr * wr;
        max_abs_r = std::max(max_abs_r, std::abs(rk));
        max_w_r = std::max(max_w_r, std::abs(wr));

        // Accumulate H_k^T * (R^-1 * r_k) into grad
        if (mk.type == MeasType::V_MAG) {
            grad[v_offset + mk.index] += w_rk;
        } else if (mk.type == MeasType::THETA_PMU) {
            if (th_idx[mk.index] >= 0) {
                grad[th_idx[mk.index]] += w_rk;
            }
        } else if (mk.type == MeasType::P_INJ) {
            const int i = mk.index;
            const double vi = est.V_hat[i];
            const double ti = est.theta_hat[i];
            const size_t row = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[row + j];
                const double bij = B[row + j];
                if (j == i) {
                    if (th_idx[i] >= 0) {
                        grad[th_idx[i]] += w_rk * (-Q_calc[i] - bij * vi * vi);
                    }
                    grad[v_offset + i] += w_rk * (P_calc[i] / vi + gij * vi);
                } else if (gij != 0.0 || bij != 0.0) {
                    const double dt = ti - est.theta_hat[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = est.V_hat[j];
                    if (th_idx[j] >= 0) {
                        grad[th_idx[j]] += w_rk * (vi * vj * (gij * s - bij * c));
                    }
                    grad[v_offset + j] += w_rk * (vi * (gij * c + bij * s));
                }
            }
        } else if (mk.type == MeasType::Q_INJ) {
            const int i = mk.index;
            const double vi = est.V_hat[i];
            const double ti = est.theta_hat[i];
            const size_t row = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[row + j];
                const double bij = B[row + j];
                if (j == i) {
                    if (th_idx[i] >= 0) {
                        grad[th_idx[i]] += w_rk * (P_calc[i] - gij * vi * vi);
                    }
                    grad[v_offset + i] += w_rk * (Q_calc[i] / vi - bij * vi);
                } else if (gij != 0.0 || bij != 0.0) {
                    const double dt = ti - est.theta_hat[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = est.V_hat[j];
                    if (th_idx[j] >= 0) {
                        grad[th_idx[j]] += w_rk * (-vi * vj * (gij * c + bij * s));
                    }
                    grad[v_offset + j] += w_rk * (vi * (gij * s - bij * c));
                }
            }
        } else {
            const auto& br = grid.branches[mk.index];
            if (br.in_service) {
                const auto yp = compute_branch_y(br);
                const int f = br.from;
                const int t = br.to;
                const double vf = est.V_hat[f];
                const double vt = est.V_hat[t];
                const double dt = est.theta_hat[f] - est.theta_hat[t];
                const double c = std::cos(dt);
                const double s = std::sin(dt);

                if (mk.type == MeasType::P_FLOW_FROM) {
                    const double d_tf = vf * vt * (-yp.gft * s + yp.bft * c);
                    const double d_vf = 2.0 * vf * yp.gff + vt * (yp.gft * c + yp.bft * s);
                    const double d_vt = vf * (yp.gft * c + yp.bft * s);
                    if (th_idx[f] >= 0) grad[th_idx[f]] += w_rk * d_tf;
                    if (th_idx[t] >= 0) grad[th_idx[t]] -= w_rk * d_tf;
                    grad[v_offset + f] += w_rk * d_vf;
                    grad[v_offset + t] += w_rk * d_vt;
                } else if (mk.type == MeasType::Q_FLOW_FROM) {
                    const double d_tf = vf * vt * (yp.gft * c + yp.bft * s);
                    const double d_vf = -2.0 * vf * yp.bff + vt * (yp.gft * s - yp.bft * c);
                    const double d_vt = vf * (yp.gft * s - yp.bft * c);
                    if (th_idx[f] >= 0) grad[th_idx[f]] += w_rk * d_tf;
                    if (th_idx[t] >= 0) grad[th_idx[t]] -= w_rk * d_tf;
                    grad[v_offset + f] += w_rk * d_vf;
                    grad[v_offset + t] += w_rk * d_vt;
                } else if (mk.type == MeasType::P_FLOW_TO) {
                    // dt_tf = theta_t - theta_f = -dt; c_tf = c, s_tf = -s
                    const double d_tt = vt * vf * (yp.gtf * s + yp.btf * c);
                    const double d_vt = 2.0 * vt * yp.gtt + vf * (yp.gtf * c - yp.btf * s);
                    const double d_vf = vt * (yp.gtf * c - yp.btf * s);
                    if (th_idx[t] >= 0) grad[th_idx[t]] += w_rk * d_tt;
                    if (th_idx[f] >= 0) grad[th_idx[f]] -= w_rk * d_tt;
                    grad[v_offset + t] += w_rk * d_vt;
                    grad[v_offset + f] += w_rk * d_vf;
                } else if (mk.type == MeasType::Q_FLOW_TO) {
                    const double d_tt = vt * vf * (yp.gtf * c - yp.btf * s);
                    const double d_vt = -2.0 * vt * yp.btt + vf * (-yp.gtf * s - yp.btf * c);
                    const double d_vf = vt * (-yp.gtf * s - yp.btf * c);
                    if (th_idx[t] >= 0) grad[th_idx[t]] += w_rk * d_tt;
                    if (th_idx[f] >= 0) grad[th_idx[f]] -= w_rk * d_tt;
                    grad[v_offset + t] += w_rk * d_vt;
                    grad[v_offset + f] += w_rk * d_vf;
                }
            }
        }
    }

    double g_inf = 0.0;
    for (double gv : grad) g_inf = std::max(g_inf, std::abs(gv));

    rep.J_calc = J_sum;
    rep.grad_inf_norm = g_inf;
    rep.max_abs_residual = max_abs_r;
    rep.max_weighted_residual = max_w_r;

    rep.stationarity_ok = std::isfinite(g_inf) && (g_inf < opts.stationarity_tol);

    if (est.reported_J >= 0.0) {
        const double j_err = std::abs(est.reported_J - J_sum);
        rep.objective_ok = std::isfinite(est.reported_J) &&
                           (j_err <= opts.j_rel_tol * std::max(1.0, J_sum));
    } else {
        rep.objective_ok = true;
    }

    if (opts.chi2_threshold > 0.0) {
        rep.chi2_ok = opts.expect_clean_chi2 ? (J_sum <= opts.chi2_threshold)
                                             : (J_sum > opts.chi2_threshold);
    } else {
        rep.chi2_ok = true;
    }

    // Optional ground-truth accuracy evaluation
    rep.accuracy_ok = true;
    if (static_cast<int>(opts.true_V.size()) == n &&
        static_cast<int>(opts.true_theta.size()) == n) {
        double max_ve = 0.0, max_te = 0.0;
        for (int i = 0; i < n; ++i) {
            max_ve = std::max(max_ve, std::abs(est.V_hat[i] - opts.true_V[i]));
            max_te = std::max(max_te, std::abs(est.theta_hat[i] - opts.true_theta[i]));
        }
        rep.max_v_err_pu = max_ve;
        rep.max_theta_err_rad = max_te;
        if (opts.max_v_err_tol > 0.0) {
            rep.accuracy_ok = (max_ve < opts.max_v_err_tol);
        }
    }

    rep.all_ok = rep.valid_inputs && rep.stationarity_ok && rep.objective_ok &&
                 rep.chi2_ok && rep.accuracy_ok;
    return rep;
}

// ----------------------------------------------------------------------------
// 2. Verify Bad-Data / Meter-Spoofing Cyber-Attack Detection & Recovery
// ----------------------------------------------------------------------------
inline BadDataOracleReport verify_bad_data_defense(
    const Grid& grid,
    const std::vector<Measurement>& raw_meas,
    const std::vector<int>& ground_truth_bad_indices,
    const BadDataDefenseResult& def,
    const BadDataOracleOptions& opts = BadDataOracleOptions{}) {

    BadDataOracleReport rep;
    const int m = static_cast<int>(raw_meas.size());
    const int n = static_cast<int>(grid.buses.size());
    if (n == 0 || m == 0) return rep;

    // Validate index ranges in ground_truth and identified_bad_indices
    for (int idx : ground_truth_bad_indices) {
        if (idx < 0 || idx >= m) return rep;
    }
    for (int idx : def.identified_bad_indices) {
        if (idx < 0 || idx >= m) return rep;
    }
    rep.valid_inputs = true;

    const int nx = 2 * n - 1;
    int pre_active = 0;
    for (const auto& mk : raw_meas) {
        if (mk.active) pre_active++;
    }
    const double tau_pre = (def.chi2_threshold_pre > 0.0)
                               ? def.chi2_threshold_pre
                               : chi2_threshold_99(pre_active - nx);

    // 1. Verify pre-removal WLS estimate
    WLSOracleOptions pre_opts;
    pre_opts.stationarity_tol = opts.stationarity_tol;
    pre_opts.j_rel_tol = opts.j_rel_tol;
    pre_opts.chi2_threshold = tau_pre;
    pre_opts.expect_clean_chi2 = ground_truth_bad_indices.empty();

    auto pre_rep = verify_wls_state(grid, raw_meas, def.pre_estimate, pre_opts);
    rep.J_pre = pre_rep.J_calc;
    rep.grad_inf_pre = pre_rep.grad_inf_norm;
    rep.pre_wls_ok = pre_rep.valid_inputs && pre_rep.stationarity_ok && pre_rep.objective_ok;

    // 2. Verify attack detection flag matches ground truth & Chi-Square alarm
    const bool expect_attack = !ground_truth_bad_indices.empty();
    if (expect_attack) {
        rep.detection_ok = def.attack_detected && (pre_rep.J_calc > tau_pre);
    } else {
        rep.detection_ok = (!def.attack_detected) && (pre_rep.J_calc <= tau_pre);
    }

    // 3. Exact meter localization check (set equality: 100% precision & recall)
    std::vector<int> gt_sorted = ground_truth_bad_indices;
    std::vector<int> id_sorted = def.identified_bad_indices;
    std::sort(gt_sorted.begin(), gt_sorted.end());
    gt_sorted.erase(std::unique(gt_sorted.begin(), gt_sorted.end()), gt_sorted.end());
    std::sort(id_sorted.begin(), id_sorted.end());
    id_sorted.erase(std::unique(id_sorted.begin(), id_sorted.end()), id_sorted.end());

    int tp = 0, fp = 0, fn = 0;
    for (int idx : id_sorted) {
        if (std::binary_search(gt_sorted.begin(), gt_sorted.end(), idx)) tp++;
        else fp++;
    }
    for (int idx : gt_sorted) {
        if (!std::binary_search(id_sorted.begin(), id_sorted.end(), idx)) fn++;
    }
    rep.true_positives = tp;
    rep.false_positives = fp;
    rep.false_negatives = fn;
    rep.localization_ok = (fp == 0 && fn == 0 &&
                           id_sorted.size() == def.identified_bad_indices.size());

    // 4. Verify post-removal (cleaned) WLS estimate with identified meters deactivated
    std::vector<Measurement> cleaned = raw_meas;
    for (int idx : id_sorted) {
        cleaned[idx].active = false;
    }
    int post_active = 0;
    for (const auto& mk : cleaned) {
        if (mk.active) post_active++;
    }
    const double tau_post = (def.chi2_threshold_post > 0.0)
                                ? def.chi2_threshold_post
                                : chi2_threshold_99(post_active - nx);

    WLSOracleOptions post_opts;
    post_opts.stationarity_tol = opts.stationarity_tol;
    post_opts.j_rel_tol = opts.j_rel_tol;
    post_opts.chi2_threshold = tau_post;
    post_opts.expect_clean_chi2 = true;
    post_opts.max_v_err_tol = opts.max_v_err_tol;
    post_opts.true_V = opts.true_V;
    post_opts.true_theta = opts.true_theta;

    auto post_rep = verify_wls_state(grid, cleaned, def.post_estimate, post_opts);
    rep.J_post = post_rep.J_calc;
    rep.grad_inf_post = post_rep.grad_inf_norm;
    rep.max_v_err_post_pu = post_rep.max_v_err_pu;
    rep.max_theta_err_post_rad = post_rep.max_theta_err_rad;
    rep.post_wls_ok = post_rep.valid_inputs && post_rep.stationarity_ok && post_rep.objective_ok;
    rep.post_chi2_clean = post_rep.chi2_ok;
    rep.accuracy_ok = post_rep.accuracy_ok;

    rep.all_ok = rep.valid_inputs && rep.pre_wls_ok && rep.detection_ok &&
                 rep.localization_ok && rep.post_wls_ok && rep.post_chi2_clean &&
                 rep.accuracy_ok;
    return rep;
}

// ----------------------------------------------------------------------------
// 3. Verify Optimal Transmission Switching (OTS) Topology, Physics & Cost
// ----------------------------------------------------------------------------
inline OTSOracleReport verify_ots(const Grid& base_grid,
                                  const PowerFlowSolution& base_sol,
                                  const OTSCandidate& cand,
                                  const OTSOracleOptions& opts = OTSOracleOptions{}) {
    OTSOracleReport rep;
    const int n = static_cast<int>(base_grid.buses.size());
    const int nl = static_cast<int>(base_grid.branches.size());
    const int ng = static_cast<int>(base_grid.gens.size());

    if (n == 0 || nl == 0 || ng == 0) return rep;
    if (opts.require_at_least_one_open && cand.opened_branches.empty()) return rep;
    if (!cand.switched_pg_mw.empty() && static_cast<int>(cand.switched_pg_mw.size()) != ng) return rep;
    if (!cand.switched_vg_pu.empty() && static_cast<int>(cand.switched_vg_pu.size()) != ng) return rep;

    // Validate opened branch indices (in-range, no duplicates, originally in-service)
    std::vector<uint8_t> opened_mask(nl, 0);
    for (int br : cand.opened_branches) {
        if (br < 0 || br >= nl || opened_mask[br] != 0 || !base_grid.branches[br].in_service) {
            return rep;
        }
        opened_mask[br] = 1;
    }
    rep.opened_count = static_cast<int>(cand.opened_branches.size());
    rep.valid_inputs = true;

    // Build switched grid independently
    Grid sw_grid = base_grid;
    for (int br : cand.opened_branches) {
        sw_grid.branches[br].in_service = false;
    }
    if (!cand.switched_pg_mw.empty()) {
        for (int g = 0; g < ng; ++g) {
            if (!std::isfinite(cand.switched_pg_mw[g])) {
                rep.valid_inputs = false;
                return rep;
            }
            if (sw_grid.gens[g].in_service) {
                sw_grid.gens[g].pg_mw = cand.switched_pg_mw[g];
            }
        }
    }
    if (!cand.switched_vg_pu.empty()) {
        for (int g = 0; g < ng; ++g) {
            if (!std::isfinite(cand.switched_vg_pu[g]) || cand.switched_vg_pu[g] <= 0.0) {
                rep.valid_inputs = false;
                return rep;
            }
            if (sw_grid.gens[g].in_service) {
                sw_grid.gens[g].vg_pu = cand.switched_vg_pu[g];
                if (sw_grid.buses[sw_grid.gens[g].bus].type != BusType::PQ) {
                    sw_grid.buses[sw_grid.gens[g].bus].v_init = cand.switched_vg_pu[g];
                }
            }
        }
    }

    // 1. Connectivity check via BFS from slack bus on switched grid
    int slack_bus = -1;
    for (int i = 0; i < n; ++i) {
        if (sw_grid.buses[i].type == BusType::SLACK) {
            slack_bus = i;
            break;
        }
    }
    if (slack_bus < 0) return rep;

    std::vector<std::vector<int>> adj(n);
    for (const auto& br : sw_grid.branches) {
        if (!br.in_service) continue;
        adj[br.from].push_back(br.to);
        adj[br.to].push_back(br.from);
    }

    std::vector<uint8_t> visited(n, 0);
    std::queue<int> q;
    visited[slack_bus] = 1;
    q.push(slack_bus);
    while (!q.empty()) {
        int u = q.front();
        q.pop();
        for (int v : adj[u]) {
            if (!visited[v]) {
                visited[v] = 1;
                q.push(v);
            }
        }
    }

    int iso = 0;
    int iso_load = 0;
    for (int i = 0; i < n; ++i) {
        if (!visited[i]) {
            iso++;
            if (std::abs(sw_grid.buses[i].pd_mw) > 1e-9 || std::abs(sw_grid.buses[i].qd_mvar) > 1e-9) {
                iso_load++;
            }
        }
    }
    rep.isolated_buses = iso;
    rep.isolated_load_buses = iso_load;
    rep.topology_connected = (iso == 0 && iso_load == 0);

    // 2. Verify all-lines-closed baseline & switched grid via frozen v1 oracle::verify
    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = opts.mismatch_tol_pu;
    pf_opts.v_tol_pu = opts.v_tol_pu;
    pf_opts.gen_tol_mw = opts.gen_tol_mw;
    pf_opts.thermal_tol_mva = opts.thermal_tol_mva;
    pf_opts.enforce_voltage_bounds = opts.enforce_voltage_bounds;
    pf_opts.enforce_gen_bounds = opts.enforce_gen_bounds;
    pf_opts.enforce_thermal_limits = opts.enforce_thermal_limits;

    rep.base_pf_report = oracle::verify(base_grid, base_sol, pf_opts);
    rep.base_pf_ok = rep.base_pf_report.all_ok;
    rep.base_cost_per_hr = rep.base_pf_report.total_cost_per_hr;
    rep.base_max_loading_pct = rep.base_pf_report.max_line_loading_pct;

    rep.switched_pf_report = oracle::verify(sw_grid, cand.switched_sol, pf_opts);
    rep.switched_pf_ok = rep.switched_pf_report.all_ok;
    rep.switched_cost_per_hr = rep.switched_pf_report.total_cost_per_hr;
    rep.switched_max_loading_pct = rep.switched_pf_report.max_line_loading_pct;
    rep.switched_max_mismatch_pu = rep.switched_pf_report.max_mismatch_pu;

    // 3. Cost improvement check
    rep.cost_savings_per_hr = rep.base_cost_per_hr - rep.switched_cost_per_hr;
    rep.cost_savings_pct = (rep.base_cost_per_hr > 1e-9)
                               ? (100.0 * rep.cost_savings_per_hr / rep.base_cost_per_hr)
                               : 0.0;
    rep.cost_strictly_lower = (rep.cost_savings_per_hr > opts.min_cost_improvement_usd);

    rep.savings_ok = (rep.cost_savings_pct >= opts.min_savings_pct);
    if (cand.reported_savings_pct >= 0.0) {
        if (!std::isfinite(cand.reported_savings_pct) ||
            std::abs(cand.reported_savings_pct - rep.cost_savings_pct) > opts.savings_report_tol_pct) {
            rep.savings_ok = false;
        }
    }

    rep.all_ok = rep.valid_inputs && rep.topology_connected &&
                 rep.base_pf_ok && rep.switched_pf_ok &&
                 rep.cost_strictly_lower && rep.savings_ok;
    return rep;
}

} // namespace oracle_v4
} // namespace northstar
