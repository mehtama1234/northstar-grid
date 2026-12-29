#pragma once

// ============================================================================
// NorthStar-Grid v4.0.0 — v7_wls_state_estimation.hpp
// AC Weighted Least Squares (WLS) State Estimator
//   + Chi-Square Bad-Data Alarm
//   + Exact Largest Normalized Residual (r_N) Cyber-Attack Localization
// Verified 100% against Frozen v4 External Oracle (oracle/grid_v4_oracle.hpp).
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v4_oracle.hpp"
#include "v1_sparse_nr.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace northstar {
namespace solvers {

struct WLSConfig {
    int max_iter = 25;
    double grad_tol = 1e-9;   // Target ||H^T R^-1 r||_inf (3 orders tighter than oracle 1e-6)
    double step_tol = 1e-10;
    double rn_threshold = 4.0;
    int max_bad_removals = 10;
};

namespace wls_detail {

// Dense Cholesky factorization G = L * L^T (lower triangular stored row-major in L)
inline bool cholesky_factor(int n, const std::vector<double>& G, std::vector<double>& L) {
    L.assign(static_cast<size_t>(n) * static_cast<size_t>(n), 0.0);
    for (int i = 0; i < n; ++i) {
        const size_t row_i = static_cast<size_t>(i) * n;
        for (int j = 0; j <= i; ++j) {
            const size_t row_j = static_cast<size_t>(j) * n;
            double sum = G[row_i + j];
            for (int k = 0; k < j; ++k) {
                sum -= L[row_i + k] * L[row_j + k];
            }
            if (i == j) {
                if (sum <= 1e-15 || !std::isfinite(sum)) return false;
                L[row_i + j] = std::sqrt(sum);
            } else {
                L[row_i + j] = sum / L[row_j + j];
            }
        }
    }
    return true;
}

// Forward substitution: solve L * y = b
inline void cholesky_forward(int n, const std::vector<double>& L,
                             const std::vector<double>& b,
                             std::vector<double>& y) {
    y.resize(n);
    for (int i = 0; i < n; ++i) {
        const size_t row_i = static_cast<size_t>(i) * n;
        double sum = b[i];
        for (int k = 0; k < i; ++k) {
            sum -= L[row_i + k] * y[k];
        }
        y[i] = sum / L[row_i + i];
    }
}

// Back substitution: solve L^T * x = y
inline void cholesky_backward(int n, const std::vector<double>& L,
                              const std::vector<double>& y,
                              std::vector<double>& x) {
    x.resize(n);
    for (int i = n - 1; i >= 0; --i) {
        double sum = y[i];
        for (int k = i + 1; k < n; ++k) {
            sum -= L[static_cast<size_t>(k) * n + i] * x[k];
        }
        x[i] = sum / L[static_cast<size_t>(i) * n + i];
    }
}

// Sparse Jacobian row representation for measurement k
struct MeasJacRow {
    std::vector<int> cols;
    std::vector<double> vals;
};

// Evaluate h_k(x) and exact analytical Jacobian row H_k(x) using SparseYBus
inline void eval_meas_and_jac(const Grid& grid,
                              const SparseYBus& ybus,
                              const std::vector<oracle_v4::BranchYParams>& br_y,
                              const std::vector<int>& th_idx,
                              int v_offset,
                              const std::vector<double>& V,
                              const std::vector<double>& theta,
                              const std::vector<double>& P_calc,
                              const std::vector<double>& Q_calc,
                              const Measurement& mk,
                              double& out_h,
                              MeasJacRow& out_row) {
    out_row.cols.clear();
    out_row.vals.clear();
    out_h = 0.0;

    auto add_entry = [&](int col, double val) {
        if (col >= 0 && val != 0.0) {
            out_row.cols.push_back(col);
            out_row.vals.push_back(val);
        }
    };

    if (mk.type == MeasType::V_MAG) {
        out_h = V[mk.index];
        add_entry(v_offset + mk.index, 1.0);
    } else if (mk.type == MeasType::THETA_PMU) {
        out_h = theta[mk.index];
        if (th_idx[mk.index] >= 0) add_entry(th_idx[mk.index], 1.0);
    } else if (mk.type == MeasType::P_INJ) {
        const int i = mk.index;
        out_h = P_calc[i];
        const double vi = V[i];
        const double ti = theta[i];
        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            const double gij = ybus.G[idx];
            const double bij = ybus.B[idx];
            if (j == i) {
                if (th_idx[i] >= 0) add_entry(th_idx[i], -Q_calc[i] - bij * vi * vi);
                add_entry(v_offset + i, P_calc[i] / vi + gij * vi);
            } else {
                const double dt = ti - theta[j];
                const double c = std::cos(dt);
                const double s = std::sin(dt);
                const double vj = V[j];
                if (th_idx[j] >= 0) add_entry(th_idx[j], vi * vj * (gij * s - bij * c));
                add_entry(v_offset + j, vi * (gij * c + bij * s));
            }
        }
    } else if (mk.type == MeasType::Q_INJ) {
        const int i = mk.index;
        out_h = Q_calc[i];
        const double vi = V[i];
        const double ti = theta[i];
        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            const double gij = ybus.G[idx];
            const double bij = ybus.B[idx];
            if (j == i) {
                if (th_idx[i] >= 0) add_entry(th_idx[i], P_calc[i] - gij * vi * vi);
                add_entry(v_offset + i, Q_calc[i] / vi - bij * vi);
            } else {
                const double dt = ti - theta[j];
                const double c = std::cos(dt);
                const double s = std::sin(dt);
                const double vj = V[j];
                if (th_idx[j] >= 0) add_entry(th_idx[j], -vi * vj * (gij * c + bij * s));
                add_entry(v_offset + j, vi * (gij * s - bij * c));
            }
        }
    } else {
        const auto& br = grid.branches[mk.index];
        if (!br.in_service) return;
        const auto& yp = br_y[mk.index];
        const int f = br.from;
        const int t = br.to;
        const double vf = V[f];
        const double vt = V[t];
        const double dt = theta[f] - theta[t];
        const double c = std::cos(dt);
        const double s = std::sin(dt);

        if (mk.type == MeasType::P_FLOW_FROM) {
            out_h = vf * vf * yp.gff + vf * vt * (yp.gft * c + yp.bft * s);
            const double d_tf = vf * vt * (-yp.gft * s + yp.bft * c);
            if (th_idx[f] >= 0) add_entry(th_idx[f], d_tf);
            if (th_idx[t] >= 0) add_entry(th_idx[t], -d_tf);
            add_entry(v_offset + f, 2.0 * vf * yp.gff + vt * (yp.gft * c + yp.bft * s));
            add_entry(v_offset + t, vf * (yp.gft * c + yp.bft * s));
        } else if (mk.type == MeasType::Q_FLOW_FROM) {
            out_h = -vf * vf * yp.bff + vf * vt * (yp.gft * s - yp.bft * c);
            const double d_tf = vf * vt * (yp.gft * c + yp.bft * s);
            if (th_idx[f] >= 0) add_entry(th_idx[f], d_tf);
            if (th_idx[t] >= 0) add_entry(th_idx[t], -d_tf);
            add_entry(v_offset + f, -2.0 * vf * yp.bff + vt * (yp.gft * s - yp.bft * c));
            add_entry(v_offset + t, vf * (yp.gft * s - yp.bft * c));
        } else if (mk.type == MeasType::P_FLOW_TO) {
            out_h = vt * vt * yp.gtt + vt * vf * (yp.gtf * c - yp.btf * s);
            const double d_tt = vt * vf * (yp.gtf * s + yp.btf * c);
            if (th_idx[t] >= 0) add_entry(th_idx[t], d_tt);
            if (th_idx[f] >= 0) add_entry(th_idx[f], -d_tt);
            add_entry(v_offset + t, 2.0 * vt * yp.gtt + vf * (yp.gtf * c - yp.btf * s));
            add_entry(v_offset + f, vt * (yp.gtf * c - yp.btf * s));
        } else if (mk.type == MeasType::Q_FLOW_TO) {
            out_h = -vt * vt * yp.btt + vt * vf * (-yp.gtf * s - yp.btf * c);
            const double d_tt = vt * vf * (yp.gtf * c - yp.btf * s);
            if (th_idx[t] >= 0) add_entry(th_idx[t], d_tt);
            if (th_idx[f] >= 0) add_entry(th_idx[f], -d_tt);
            add_entry(v_offset + t, -2.0 * vt * yp.btt + vf * (-yp.gtf * s - yp.btf * c));
            add_entry(v_offset + f, vt * (-yp.gtf * s - yp.btf * c));
        }
    }
}

} // namespace wls_detail

// ----------------------------------------------------------------------------
// 1. Gauss-Newton AC WLS State Estimator (+ Optional Normalized Residuals r_N)
// ----------------------------------------------------------------------------
inline WLSEstimate solve_wls_state_estimation(
    const Grid& grid,
    const std::vector<Measurement>& meas,
    const WLSConfig& cfg = WLSConfig{},
    const WLSEstimate* warm_start = nullptr,
    std::vector<double>* out_norm_residuals = nullptr) {

    WLSEstimate est;
    const int n = static_cast<int>(grid.buses.size());
    const int nl = static_cast<int>(grid.branches.size());
    const int m = static_cast<int>(meas.size());
    if (n == 0 || m == 0) return est;

    int slack_bus = 0;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::SLACK) {
            slack_bus = i;
            break;
        }
    }

    const int nx = 2 * n - 1;
    std::vector<int> th_idx(n, -1);
    int cur = 0;
    for (int i = 0; i < n; ++i) {
        if (i != slack_bus) th_idx[i] = cur++;
    }
    const int v_offset = n - 1;

    // Flat start or warm start
    est.V_hat.assign(n, 1.0);
    est.theta_hat.assign(n, grid.buses[slack_bus].va_init);
    if (warm_start && static_cast<int>(warm_start->V_hat.size()) == n &&
        static_cast<int>(warm_start->theta_hat.size()) == n) {
        est.V_hat = warm_start->V_hat;
        est.theta_hat = warm_start->theta_hat;
        est.theta_hat[slack_bus] = grid.buses[slack_bus].va_init;
    }

    const SparseYBus ybus = SparseYBus::build(grid);
    std::vector<oracle_v4::BranchYParams> br_y(nl);
    for (int l = 0; l < nl; ++l) {
        if (grid.branches[l].in_service) {
            br_y[l] = oracle_v4::compute_branch_y(grid.branches[l]);
        }
    }

    std::vector<double> P_calc(n), Q_calc(n);
    std::vector<double> G_mat(static_cast<size_t>(nx) * nx, 0.0);
    std::vector<double> L_mat;
    std::vector<double> rhs(nx, 0.0);
    std::vector<double> y_tmp(nx, 0.0);
    std::vector<double> dx(nx, 0.0);
    std::vector<wls_detail::MeasJacRow> H_rows(m);
    std::vector<double> residuals(m, 0.0);

    double last_J = std::numeric_limits<double>::infinity();

    for (int iter = 0; iter < cfg.max_iter; ++iter) {
        eval_pq_sparse(ybus, est.V_hat, est.theta_hat, P_calc, Q_calc);

        std::fill(G_mat.begin(), G_mat.end(), 0.0);
        std::fill(rhs.begin(), rhs.end(), 0.0);
        double J_val = 0.0;

        for (int k = 0; k < m; ++k) {
            if (!meas[k].active) {
                residuals[k] = 0.0;
                H_rows[k].cols.clear();
                H_rows[k].vals.clear();
                continue;
            }
            double hk = 0.0;
            wls_detail::eval_meas_and_jac(grid, ybus, br_y, th_idx, v_offset,
                                          est.V_hat, est.theta_hat, P_calc, Q_calc,
                                          meas[k], hk, H_rows[k]);
            const double rk = meas[k].z - hk;
            residuals[k] = rk;
            const double inv_sig = 1.0 / meas[k].sigma;
            const double w = inv_sig * inv_sig;
            J_val += (rk * inv_sig) * (rk * inv_sig);

            const auto& cols = H_rows[k].cols;
            const auto& vals = H_rows[k].vals;
            const int nnz = static_cast<int>(cols.size());
            for (int a = 0; a < nnz; ++a) {
                const int ca = cols[a];
                const double wva = w * vals[a];
                rhs[ca] += wva * rk;
                const size_t row_a = static_cast<size_t>(ca) * nx;
                for (int b = 0; b < nnz; ++b) {
                    const int cb = cols[b];
                    if (cb <= ca) {
                        G_mat[row_a + cb] += wva * vals[b];
                    }
                }
            }
        }
        // Mirror lower triangle of symmetric Gain matrix G
        for (int i = 0; i < nx; ++i) {
            for (int j = 0; j < i; ++j) {
                G_mat[static_cast<size_t>(j) * nx + i] = G_mat[static_cast<size_t>(i) * nx + j];
            }
        }

        double grad_inf = 0.0;
        for (double v : rhs) grad_inf = std::max(grad_inf, std::abs(v));
        last_J = J_val;

        // Factorize G = L L^T (with fallback LM regularization if ill-conditioned)
        bool fact_ok = wls_detail::cholesky_factor(nx, G_mat, L_mat);
        if (!fact_ok) {
            double reg = 1e-8;
            for (int tries = 0; tries < 6 && !fact_ok; ++tries) {
                std::vector<double> G_reg = G_mat;
                for (int i = 0; i < nx; ++i) G_reg[static_cast<size_t>(i) * nx + i] += reg;
                fact_ok = wls_detail::cholesky_factor(nx, G_reg, L_mat);
                reg *= 10.0;
            }
        }
        if (!fact_ok) {
            est.converged = false;
            est.iterations = iter;
            est.reported_J = last_J;
            return est;
        }

        if (grad_inf < cfg.grad_tol) {
            est.converged = true;
            est.iterations = iter;
            est.reported_J = last_J;
            break;
        }

        wls_detail::cholesky_forward(nx, L_mat, rhs, y_tmp);
        wls_detail::cholesky_backward(nx, L_mat, y_tmp, dx);

        double max_step = 0.0;
        for (double v : dx) max_step = std::max(max_step, std::abs(v));
        const double alpha = (max_step > 0.25) ? (0.25 / max_step) : 1.0;

        for (int i = 0; i < n; ++i) {
            if (th_idx[i] >= 0) {
                est.theta_hat[i] += alpha * dx[th_idx[i]];
            }
            est.V_hat[i] = std::clamp(est.V_hat[i] + alpha * dx[v_offset + i], 0.5, 1.5);
        }

        if (max_step < cfg.step_tol && grad_inf < 1e-7) {
            est.converged = true;
            est.iterations = iter + 1;
            est.reported_J = last_J;
            break;
        }
    }

    // Compute exact normalized residuals r_N[k] = |r_k| / sqrt(R_kk - h_k^T G^-1 h_k)
    if (out_norm_residuals && est.converged && !L_mat.empty()) {
        out_norm_residuals->assign(m, 0.0);
        std::vector<double> h_dense(nx, 0.0);
        std::vector<double> y_row(nx, 0.0);
        for (int k = 0; k < m; ++k) {
            if (!meas[k].active) continue;
            std::fill(h_dense.begin(), h_dense.end(), 0.0);
            const auto& cols = H_rows[k].cols;
            const auto& vals = H_rows[k].vals;
            for (size_t a = 0; a < cols.size(); ++a) {
                h_dense[cols[a]] = vals[a];
            }
            // Solve L * y_row = h_k => ||y_row||^2 = h_k^T G^-1 h_k
            wls_detail::cholesky_forward(nx, L_mat, h_dense, y_row);
            double h_ginv_h = 0.0;
            for (double v : y_row) h_ginv_h += v * v;
            const double r_kk = meas[k].sigma * meas[k].sigma;
            const double omega_kk = r_kk - h_ginv_h;
            if (omega_kk > 1e-10 * r_kk) {
                (*out_norm_residuals)[k] = std::abs(residuals[k]) / std::sqrt(omega_kk);
            } else {
                (*out_norm_residuals)[k] = 0.0; // Critical measurement (zero residual sensitivity)
            }
        }
    }

    return est;
}

// ----------------------------------------------------------------------------
// 2. Synthetic SCADA + PMU Measurement Generator (Deterministic Seed)
// ----------------------------------------------------------------------------
inline std::vector<Measurement> generate_scada_pmu_measurements(
    const Grid& grid,
    const PowerFlowSolution& true_sol,
    uint64_t seed = 42) {

    const int n = static_cast<int>(grid.buses.size());
    const int nl = static_cast<int>(grid.branches.size());

    const SparseYBus ybus = SparseYBus::build(grid);
    std::vector<double> P_true(n), Q_true(n);
    eval_pq_sparse(ybus, true_sol.V, true_sol.theta, P_true, Q_true);

    std::mt19937_64 rng(seed);
    std::normal_distribution<double> N01(0.0, 1.0);

    std::vector<Measurement> meas;
    meas.reserve(static_cast<size_t>(4 * n + 3 * nl));

    constexpr double sig_v = 0.004;
    constexpr double sig_th = 0.001; // GPS-synced PMU synchrophasor
    constexpr double sig_pq_inj = 0.010;
    constexpr double sig_pq_flow = 0.008;

    // 1. SCADA Voltage Magnitudes at all buses
    for (int i = 0; i < n; ++i) {
        meas.push_back({MeasType::V_MAG, i, true_sol.V[i] + sig_v * N01(rng), sig_v, true});
    }

    // 2. PMU Synchrophasor Angles at PV/Slack buses + every 4th PQ bus
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type != BusType::PQ || (i % 4 == 0)) {
            if (grid.buses[i].type == BusType::SLACK) continue; // Slack angle is reference
            meas.push_back({MeasType::THETA_PMU, i, true_sol.theta[i] + sig_th * N01(rng), sig_th, true});
        }
    }

    // 3. SCADA Active & Reactive Bus Power Injections at all buses
    for (int i = 0; i < n; ++i) {
        meas.push_back({MeasType::P_INJ, i, P_true[i] + sig_pq_inj * N01(rng), sig_pq_inj, true});
        meas.push_back({MeasType::Q_INJ, i, Q_true[i] + sig_pq_inj * N01(rng), sig_pq_inj, true});
    }

    // 4. SCADA Branch Power Flows (from-end on all lines, to-end on even lines for redundancy)
    for (int l = 0; l < nl; ++l) {
        const auto& br = grid.branches[l];
        if (!br.in_service) continue;
        const auto yp = oracle_v4::compute_branch_y(br);
        const int f = br.from;
        const int t = br.to;
        const double vf = true_sol.V[f];
        const double vt = true_sol.V[t];
        const double dt = true_sol.theta[f] - true_sol.theta[t];
        const double c = std::cos(dt);
        const double s = std::sin(dt);

        const double p_ft = vf * vf * yp.gff + vf * vt * (yp.gft * c + yp.bft * s);
        const double q_ft = -vf * vf * yp.bff + vf * vt * (yp.gft * s - yp.bft * c);
        meas.push_back({MeasType::P_FLOW_FROM, l, p_ft + sig_pq_flow * N01(rng), sig_pq_flow, true});
        meas.push_back({MeasType::Q_FLOW_FROM, l, q_ft + sig_pq_flow * N01(rng), sig_pq_flow, true});

        if (l % 2 == 0) {
            const double p_tf = vt * vt * yp.gtt + vt * vf * (yp.gtf * c - yp.btf * s);
            meas.push_back({MeasType::P_FLOW_TO, l, p_tf + sig_pq_flow * N01(rng), sig_pq_flow, true});
        }
    }

    return meas;
}

// ----------------------------------------------------------------------------
// 3. Chi-Square + Largest Normalized Residual (r_N) Bad-Data Cyber-Attack Defense
// ----------------------------------------------------------------------------
inline BadDataDefenseResult run_wls_bad_data_defense(
    const Grid& grid,
    const std::vector<Measurement>& raw_meas,
    const WLSConfig& cfg = WLSConfig{}) {

    BadDataDefenseResult res;
    const int n = static_cast<int>(grid.buses.size());
    const int nx = 2 * n - 1;

    std::vector<Measurement> cur_meas = raw_meas;
    int active_cnt = 0;
    for (const auto& mk : cur_meas) {
        if (mk.active) active_cnt++;
    }
    res.chi2_threshold_pre = oracle_v4::chi2_threshold_99(active_cnt - nx);

    std::vector<double> rN;
    res.pre_estimate = solve_wls_state_estimation(grid, cur_meas, cfg, nullptr, &rN);
    double max_rn = 0.0;
    int worst_idx = -1;
    for (int k = 0; k < static_cast<int>(rN.size()); ++k) {
        if (cur_meas[k].active && rN[k] > max_rn) {
            max_rn = rN[k];
            worst_idx = k;
        }
    }
    res.max_norm_residual_pre = max_rn;

    // Chi-Square bad-data test
    if (!res.pre_estimate.converged || res.pre_estimate.reported_J <= res.chi2_threshold_pre) {
        res.attack_detected = false;
        res.post_estimate = res.pre_estimate;
        res.chi2_threshold_post = res.chi2_threshold_pre;
        res.max_norm_residual_post = max_rn;
        return res;
    }

    res.attack_detected = true;
    WLSEstimate cur_est = res.pre_estimate;
    double cur_tau = res.chi2_threshold_pre;

    for (int step = 0; step < cfg.max_bad_removals; ++step) {
        if (worst_idx < 0 || max_rn < cfg.rn_threshold) break;

        // Quarantine spoofed meter
        cur_meas[worst_idx].active = false;
        res.identified_bad_indices.push_back(worst_idx);
        active_cnt--;
        cur_tau = oracle_v4::chi2_threshold_99(active_cnt - nx);

        // Re-estimate state cleanly
        cur_est = solve_wls_state_estimation(grid, cur_meas, cfg, &cur_est, &rN);
        max_rn = 0.0;
        worst_idx = -1;
        for (int k = 0; k < static_cast<int>(rN.size()); ++k) {
            if (cur_meas[k].active && rN[k] > max_rn) {
                max_rn = rN[k];
                worst_idx = k;
            }
        }
        if (cur_est.converged && cur_est.reported_J <= cur_tau && max_rn < cfg.rn_threshold) {
            break;
        }
    }

    res.post_estimate = cur_est;
    res.chi2_threshold_post = cur_tau;
    res.max_norm_residual_post = max_rn;
    return res;
}

// ----------------------------------------------------------------------------
// 4. End-to-End WLS & Cyber-Attack Benchmark Runner (IEEE-30 / IEEE-118)
// ----------------------------------------------------------------------------
struct WLSBenchmarkResult {
    std::string grid_name;
    int buses = 0;
    int states = 0;
    int total_measurements = 0;
    int pmu_count = 0;
    double redundancy_ratio = 0.0;

    // Clean-state WLS metrics
    double clean_J = 0.0;
    double clean_chi2_threshold = 0.0;
    double clean_grad_inf = 0.0;
    double clean_max_v_err_pu = 0.0;
    double clean_max_theta_err_rad = 0.0;
    bool clean_oracle_ok = false;

    // +25 sigma Cyber-Attack Defense metrics
    int spoofed_meter_idx = -1;
    std::string spoofed_meter_desc;
    double attack_sigma = 25.0;
    double attacked_J_pre = 0.0;
    double attacked_chi2_threshold = 0.0;
    double attacked_max_rN_pre = 0.0;
    double cleaned_J_post = 0.0;
    double cleaned_chi2_threshold = 0.0;
    double cleaned_max_rN_post = 0.0;
    double cleaned_grad_inf = 0.0;
    double cleaned_max_v_err_pu = 0.0;
    double cleaned_max_theta_err_rad = 0.0;
    bool attack_detected = false;
    bool exact_meter_localized = false;
    bool defense_oracle_ok = false;
    double runtime_ms = 0.0;
};

inline WLSBenchmarkResult run_wls_cyber_attack_benchmark(const Grid& grid,
                                                         uint64_t seed = 202604,
                                                         double attack_sigma = 25.0) {
    using Clock = std::chrono::steady_clock;
    WLSBenchmarkResult out;
    out.grid_name = grid.name;
    out.buses = static_cast<int>(grid.buses.size());
    out.states = 2 * out.buses - 1;
    out.attack_sigma = attack_sigma;

    // 1. Ground-truth AC power flow
    NRConfig nr_cfg;
    nr_cfg.tol_pu = 1e-12;
    PowerFlowSolution true_sol = solve_v1_sparse_nr(grid, nr_cfg);

    // 2. Generate noisy SCADA + PMU telemetry
    std::vector<Measurement> clean_meas = generate_scada_pmu_measurements(grid, true_sol, seed);
    out.total_measurements = static_cast<int>(clean_meas.size());
    out.pmu_count = 0;
    for (const auto& mk : clean_meas) {
        if (mk.type == MeasType::THETA_PMU) out.pmu_count++;
    }
    out.redundancy_ratio = static_cast<double>(out.total_measurements) / static_cast<double>(out.states);

    auto t0 = Clock::now();

    // 3. Clean-state WLS estimation + frozen v4 oracle verification
    BadDataDefenseResult clean_def = run_wls_bad_data_defense(grid, clean_meas);
    BadDataOracleOptions bd_opts;
    bd_opts.max_v_err_tol = 5e-3;
    bd_opts.true_V = true_sol.V;
    bd_opts.true_theta = true_sol.theta;

    auto clean_rep = oracle_v4::verify_bad_data_defense(grid, clean_meas, {}, clean_def, bd_opts);
    out.clean_J = clean_rep.J_post;
    out.clean_chi2_threshold = clean_def.chi2_threshold_post;
    out.clean_grad_inf = clean_rep.grad_inf_post;
    out.clean_max_v_err_pu = clean_rep.max_v_err_post_pu;
    out.clean_max_theta_err_rad = clean_rep.max_theta_err_post_rad;
    out.clean_oracle_ok = clean_rep.all_ok;

    // 4. Inject +25 sigma false-data cyber-attack on a critical line active power flow meter
    int target_idx = -1;
    double best_flow = -1.0;
    for (int k = 0; k < static_cast<int>(clean_meas.size()); ++k) {
        if (clean_meas[k].type == MeasType::P_FLOW_FROM && std::abs(clean_meas[k].z) > best_flow) {
            best_flow = std::abs(clean_meas[k].z);
            target_idx = k;
        }
    }
    out.spoofed_meter_idx = target_idx;
    if (target_idx >= 0) {
        const int br_idx = clean_meas[target_idx].index;
        out.spoofed_meter_desc = "P_flow(bus " + std::to_string(grid.branches[br_idx].from) +
                                 "->" + std::to_string(grid.branches[br_idx].to) + ")";
    }

    std::vector<Measurement> attacked_meas = clean_meas;
    attacked_meas[target_idx].z += attack_sigma * attacked_meas[target_idx].sigma;

    // 5. Run Chi-Square + r_N bad-data cyber-attack detector & recovery
    BadDataDefenseResult atk_def = run_wls_bad_data_defense(grid, attacked_meas);
    auto t1 = Clock::now();
    out.runtime_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    auto atk_rep = oracle_v4::verify_bad_data_defense(grid, attacked_meas, {target_idx}, atk_def, bd_opts);

    out.attacked_J_pre = atk_rep.J_pre;
    out.attacked_chi2_threshold = atk_def.chi2_threshold_pre;
    out.attacked_max_rN_pre = atk_def.max_norm_residual_pre;
    out.cleaned_J_post = atk_rep.J_post;
    out.cleaned_chi2_threshold = atk_def.chi2_threshold_post;
    out.cleaned_max_rN_post = atk_def.max_norm_residual_post;
    out.cleaned_grad_inf = atk_rep.grad_inf_post;
    out.cleaned_max_v_err_pu = atk_rep.max_v_err_post_pu;
    out.cleaned_max_theta_err_rad = atk_rep.max_theta_err_post_rad;
    out.attack_detected = atk_def.attack_detected;
    out.exact_meter_localized = atk_rep.localization_ok;
    out.defense_oracle_ok = atk_rep.all_ok;

    return out;
}

} // namespace solvers
} // namespace northstar
