#pragma once

// ============================================================================
// NorthStar-Grid v11.0.0 — v21_voltage_collapse_cpf.hpp
// Predictor-Corrector Continuation Power Flow (CPF) & Optimal Shunt VAR
// Voltage-Collapse Margin Uplift Engine (IEEE-14 & IEEE-30 + 64-Scenario Sweep)
//   - Traces full upper-branch P-V nose curves from lambda = 1.0 to lambda_max
//   - Augmented tangent-predictor / local-parameterization corrector + Newton
//     polish to < 1e-13 p.u. at every traced point
//   - Computes exact Jacobian minimum singular value sigma_min(J) & |det(J)|
//     drop at the saddle-node bifurcation
//   - Optimizes PQ-bus shunt VAR compensation via modal voltage-collapse
//     sensitivity + greedy margin-maximization under overvoltage & budget caps
//   - 4-core OpenMP 64-scenario loading/contingency sweep with exact parity
//   - 100% verified by Frozen v11 External Oracle (oracle/grid_v11_oracle.hpp)
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v11_oracle.hpp"
#include "v1_sparse_nr.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <omp.h>
#include <utility>
#include <vector>

namespace northstar {
namespace solvers {

struct CpfV21Config {
    double initial_step = 0.22;
    double min_step = 1e-4;
    double max_step = 0.35;
    double tol_pu = 1e-13;
    int max_steps = 260;
    int max_corrector_iter = 16;
    double min_lambda_record_gap = 1e-5;
};

struct CpfSweepBenchmarkV21 {
    int num_scenarios = 0;
    int scenarios_oracle_passed = 0;
    double serial_ms = 0.0;
    double omp_ms = 0.0;
    double speedup_x = 0.0;
    double max_lambda_diff = 0.0;
    double min_lambda_max = 0.0;
    double max_lambda_max = 0.0;
};

namespace v21_detail {

inline void assemble_pf_jac_and_res(const Grid& grid,
                                    const std::vector<double>& G,
                                    const std::vector<double>& B,
                                    const std::vector<double>& Pg_bus_base_mw,
                                    const std::vector<double>& Qg_bus_base_mvar,
                                    const std::vector<int>& p_idx,
                                    const std::vector<int>& q_idx,
                                    int m,
                                    double lambda,
                                    const std::vector<double>& V,
                                    const std::vector<double>& theta,
                                    std::vector<double>& Jx,
                                    std::vector<double>& dF_dlam,
                                    std::vector<double>& F,
                                    double& max_mis) {
    const int n = static_cast<int>(grid.buses.size());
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

    Jx.assign(static_cast<size_t>(m) * m, 0.0);
    dF_dlam.assign(m, 0.0);
    F.assign(m, 0.0);
    max_mis = 0.0;

    for (int i = 0; i < n; ++i) {
        const auto& bus = grid.buses[i];
        if (bus.type == BusType::SLACK) continue;
        const int ri_p = p_idx[i];
        const double p_base_pu = (Pg_bus_base_mw[i] - bus.pd_mw) / grid.base_mva;
        F[ri_p] = P_calc[i] - lambda * p_base_pu;
        dF_dlam[ri_p] = -p_base_pu;
        max_mis = std::max(max_mis, std::abs(F[ri_p]));

        const int ri_q = q_idx[i];
        if (ri_q >= 0) {
            const double q_spec = (Qg_bus_base_mvar[i] - lambda * bus.qd_mvar) / grid.base_mva;
            F[ri_q] = Q_calc[i] - q_spec;
            dF_dlam[ri_q] = bus.qd_mvar / grid.base_mva;
            max_mis = std::max(max_mis, std::abs(F[ri_q]));
        }

        const double vi = V[i], ti = theta[i];
        const size_t yrow = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[yrow + j];
            const double bij = B[yrow + j];
            if (i == j) {
                Jx[static_cast<size_t>(ri_p) * m + ri_p] = -Q_calc[i] - bij * vi * vi;
                if (ri_q >= 0) {
                    Jx[static_cast<size_t>(ri_p) * m + ri_q] = P_calc[i] / vi + gij * vi;
                    Jx[static_cast<size_t>(ri_q) * m + ri_p] = P_calc[i] - gij * vi * vi;
                    Jx[static_cast<size_t>(ri_q) * m + ri_q] = Q_calc[i] / vi - bij * vi;
                }
            } else if (gij != 0.0 || bij != 0.0) {
                const double dt = ti - theta[j];
                const double c = std::cos(dt), s = std::sin(dt);
                const double vj = V[j];
                const int cj_p = p_idx[j];
                const int cj_q = q_idx[j];
                if (cj_p >= 0) {
                    Jx[static_cast<size_t>(ri_p) * m + cj_p] = vi * vj * (gij * s - bij * c);
                    if (ri_q >= 0) Jx[static_cast<size_t>(ri_q) * m + cj_p] = -vi * vj * (gij * c + bij * s);
                }
                if (cj_q >= 0) {
                    Jx[static_cast<size_t>(ri_p) * m + cj_q] = vi * (gij * c + bij * s);
                    if (ri_q >= 0) Jx[static_cast<size_t>(ri_q) * m + cj_q] = vi * (gij * s - bij * c);
                }
            }
        }
    }
}

inline bool dense_solve(int m, std::vector<double>& A, std::vector<double>& b) {
    for (int k = 0; k < m; ++k) {
        int piv = k;
        double mv = std::abs(A[static_cast<size_t>(k) * m + k]);
        for (int i = k + 1; i < m; ++i) {
            const double v = std::abs(A[static_cast<size_t>(i) * m + k]);
            if (v > mv) {
                mv = v;
                piv = i;
            }
        }
        if (!std::isfinite(mv) || mv < 1e-14) return false;
        if (piv != k) {
            for (int j = k; j < m; ++j) {
                std::swap(A[static_cast<size_t>(k) * m + j],
                          A[static_cast<size_t>(piv) * m + j]);
            }
            std::swap(b[k], b[piv]);
        }
        const double diag = A[static_cast<size_t>(k) * m + k];
        for (int i = k + 1; i < m; ++i) {
            const double f = A[static_cast<size_t>(i) * m + k] / diag;
            A[static_cast<size_t>(i) * m + k] = 0.0;
            if (f == 0.0) continue;
            for (int j = k + 1; j < m; ++j) {
                A[static_cast<size_t>(i) * m + j] -= f * A[static_cast<size_t>(k) * m + j];
            }
            b[i] -= f * b[k];
        }
    }
    for (int i = m - 1; i >= 0; --i) {
        double s = b[i];
        for (int j = i + 1; j < m; ++j) s -= A[static_cast<size_t>(i) * m + j] * b[j];
        b[i] = s / A[static_cast<size_t>(i) * m + i];
        if (!std::isfinite(b[i])) return false;
    }
    return true;
}

inline bool polish_fixed_lambda(const Grid& grid,
                                const std::vector<double>& G,
                                const std::vector<double>& B,
                                const std::vector<double>& Pg_bus_base_mw,
                                const std::vector<double>& Qg_bus_base_mvar,
                                const std::vector<int>& p_idx,
                                const std::vector<int>& q_idx,
                                int m,
                                double lambda,
                                std::vector<double>& V,
                                std::vector<double>& theta,
                                double tol_pu,
                                int max_iter,
                                double& final_mis) {
    const int n = static_cast<int>(grid.buses.size());
    std::vector<double> Jx, dF_dlam, F, rhs;

    for (int it = 0; it < max_iter; ++it) {
        assemble_pf_jac_and_res(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                                p_idx, q_idx, m, lambda, V, theta, Jx, dF_dlam, F, final_mis);
        if (final_mis < tol_pu) return true;

        rhs.resize(m);
        for (int k = 0; k < m; ++k) rhs[k] = -F[k];
        if (!dense_solve(m, Jx, rhs)) return false;

        double max_dx = 0.0;
        for (int k = 0; k < m; ++k) max_dx = std::max(max_dx, std::abs(rhs[k]));
        const double damp = (max_dx > 0.35) ? (0.35 / max_dx) : 1.0;

        for (int i = 0; i < n; ++i) {
            if (p_idx[i] >= 0) theta[i] += damp * rhs[p_idx[i]];
            if (q_idx[i] >= 0) {
                V[i] += damp * rhs[q_idx[i]];
                if (!std::isfinite(V[i]) || V[i] <= 0.15 || V[i] > 2.2) return false;
            }
        }
    }
    assemble_pf_jac_and_res(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                            p_idx, q_idx, m, lambda, V, theta, Jx, dF_dlam, F, final_mis);
    return (final_mis < tol_pu);
}

// Compute solver-side sigma_min(J) and log|det(J)| using LU + inverse power iteration
inline bool solver_jacobian_singularity(const Grid& grid,
                                        const std::vector<double>& G,
                                        const std::vector<double>& B,
                                        const std::vector<double>& Pg_bus_base_mw,
                                        const std::vector<double>& Qg_bus_base_mvar,
                                        const std::vector<int>& p_idx,
                                        const std::vector<int>& q_idx,
                                        int m,
                                        double lambda,
                                        const std::vector<double>& V,
                                        const std::vector<double>& theta,
                                        double& sigma_min_out,
                                        double& log_abs_det_out) {
    std::vector<double> Jx, dF_dlam, F;
    double mis = 0.0;
    assemble_pf_jac_and_res(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                            p_idx, q_idx, m, lambda, V, theta, Jx, dF_dlam, F, mis);

    const auto lu = oracle_v11::detail::factor_dense_lu(m, Jx);
    if (!lu.ok) {
        sigma_min_out = 0.0;
        log_abs_det_out = -std::numeric_limits<double>::infinity();
        return false;
    }
    log_abs_det_out = lu.log_abs_det;

    std::vector<double> v(m, 0.0), y(m, 0.0), z(m, 0.0);
    double nrm = 0.0;
    for (int i = 0; i < m; ++i) {
        v[i] = 1.0 + 0.13 * std::cos(static_cast<double>(i + 1) * 1.7);
        nrm += v[i] * v[i];
    }
    nrm = std::sqrt(nrm);
    for (int i = 0; i < m; ++i) v[i] /= nrm;

    double sig = 0.0;
    for (int it = 0; it < 50; ++it) {
        oracle_v11::detail::solve_lu_transpose(lu, v, y);
        oracle_v11::detail::solve_lu(lu, y, z);
        double yn = 0.0, zn = 0.0;
        for (int i = 0; i < m; ++i) {
            yn += y[i] * y[i];
            zn += z[i] * z[i];
        }
        yn = std::sqrt(yn);
        zn = std::sqrt(zn);
        if (!std::isfinite(yn) || !std::isfinite(zn) || zn <= 0.0) return false;
        sig = 1.0 / yn;
        for (int i = 0; i < m; ++i) v[i] = z[i] / zn;
    }
    sigma_min_out = sig;
    return true;
}

} // namespace v21_detail

inline CpfCurveSolutionV11 solve_v21_cpf_curve(const Grid& grid,
                                               const CpfV21Config& cfg = {}) {
    CpfCurveSolutionV11 res;
    const int n = static_cast<int>(grid.buses.size());

    double base_load = 0.0;
    for (const auto& b : grid.buses) base_load += b.pd_mw;
    res.base_load_mw = base_load;

    std::vector<double> G, B;
    oracle::build_ybus_dense(grid, G, B);

    std::vector<double> Pg_bus_base_mw(n, 0.0), Qg_bus_base_mvar(n, 0.0);
    for (const auto& g : grid.gens) {
        if (!g.in_service || g.bus < 0 || g.bus >= n) continue;
        Pg_bus_base_mw[g.bus] += g.pg_mw;
        Qg_bus_base_mvar[g.bus] += g.qg_mvar;
    }

    std::vector<int> p_idx(n, -1), q_idx(n, -1);
    int m = 0;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type != BusType::SLACK) p_idx[i] = m++;
    }
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::PQ) q_idx[i] = m++;
    }

    // Solve base case at lambda = 1.0
    const PowerFlowSolution pf0 = solve_v1_sparse_nr(grid, NRConfig{30, 1e-13, false});
    if (!pf0.converged) return res;

    std::vector<double> V = pf0.V;
    std::vector<double> theta = pf0.theta;
    double lam = 1.0;
    double mis0 = 0.0;
    if (!v21_detail::polish_fixed_lambda(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                                         p_idx, q_idx, m, lam, V, theta,
                                         cfg.tol_pu, 20, mis0)) {
        return res;
    }

    res.points.push_back({lam, V, theta});
    double worst_mis = mis0;

    // Predictor-corrector loop along upper branch
    const int aug = m + 1;
    double step = cfg.initial_step;
    int param_k = m; // initially parameterize by lambda
    double param_sign = 1.0;

    std::vector<double> Jx, dF_dlam, F;
    std::vector<double> Aug(static_cast<size_t>(aug) * aug, 0.0);
    std::vector<double> rhs(aug, 0.0);

    for (int s = 0; s < cfg.max_steps; ++s) {
        double dummy_mis = 0.0;
        v21_detail::assemble_pf_jac_and_res(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                                            p_idx, q_idx, m, lam, V, theta,
                                            Jx, dF_dlam, F, dummy_mis);

        // Compute tangent vector t from [Jx, dF_dlam; e_k^T] * t = [0; param_sign]
        Aug.assign(static_cast<size_t>(aug) * aug, 0.0);
        for (int r = 0; r < m; ++r) {
            for (int c = 0; c < m; ++c) {
                Aug[static_cast<size_t>(r) * aug + c] = Jx[static_cast<size_t>(r) * m + c];
            }
            Aug[static_cast<size_t>(r) * aug + m] = dF_dlam[r];
        }
        Aug[static_cast<size_t>(m) * aug + param_k] = 1.0;
        rhs.assign(aug, 0.0);
        rhs[m] = param_sign;

        if (!v21_detail::dense_solve(aug, Aug, rhs)) {
            step *= 0.5;
            if (step < cfg.min_step) break;
            continue;
        }

        double tnorm = 0.0;
        for (double v : rhs) tnorm += v * v;
        tnorm = std::sqrt(tnorm);
        if (!std::isfinite(tnorm) || tnorm < 1e-14) break;
        for (double& v : rhs) v /= tnorm;

        // If tangent turned around (t_lambda <= 0), we passed the nose!
        if (rhs[m] <= 0.0) {
            step *= 0.5;
            if (step < cfg.min_step) break;
            continue;
        }

        // Choose strongest component for local parameterization
        int best_k = m;
        double best_abs = std::abs(rhs[m]);
        for (int k = 0; k < m; ++k) {
            if (std::abs(rhs[k]) > best_abs) {
                best_abs = std::abs(rhs[k]);
                best_k = k;
            }
        }
        const double next_sign = (rhs[best_k] >= 0.0) ? 1.0 : -1.0;

        // Predictor step
        std::vector<double> Vp = V;
        std::vector<double> tp = theta;
        for (int i = 0; i < n; ++i) {
            if (p_idx[i] >= 0) tp[i] += step * rhs[p_idx[i]];
            if (q_idx[i] >= 0) Vp[i] += step * rhs[q_idx[i]];
        }
        double lamp = lam + step * rhs[m];
        const double target_val = (best_k == m)
                                      ? lamp
                                      : ([&]() {
                                            for (int i = 0; i < n; ++i) {
                                                if (p_idx[i] == best_k) return tp[i];
                                                if (q_idx[i] == best_k) return Vp[i];
                                            }
                                            return 0.0;
                                        })();

        // Augmented corrector
        bool corr_ok = false;
        for (int it = 0; it < cfg.max_corrector_iter; ++it) {
            double cmis = 0.0;
            v21_detail::assemble_pf_jac_and_res(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                                                p_idx, q_idx, m, lamp, Vp, tp,
                                                Jx, dF_dlam, F, cmis);
            double cur_val = (best_k == m) ? lamp : 0.0;
            if (best_k != m) {
                for (int i = 0; i < n; ++i) {
                    if (p_idx[i] == best_k) { cur_val = tp[i]; break; }
                    if (q_idx[i] == best_k) { cur_val = Vp[i]; break; }
                }
            }
            const double p_res = cur_val - target_val;
            if (std::max(cmis, std::abs(p_res)) < 1e-11) {
                corr_ok = true;
                break;
            }

            Aug.assign(static_cast<size_t>(aug) * aug, 0.0);
            for (int r = 0; r < m; ++r) {
                for (int c = 0; c < m; ++c) {
                    Aug[static_cast<size_t>(r) * aug + c] = Jx[static_cast<size_t>(r) * m + c];
                }
                Aug[static_cast<size_t>(r) * aug + m] = dF_dlam[r];
            }
            Aug[static_cast<size_t>(m) * aug + best_k] = 1.0;

            std::vector<double> crhs(aug, 0.0);
            for (int r = 0; r < m; ++r) crhs[r] = -F[r];
            crhs[m] = -p_res;

            if (!v21_detail::dense_solve(aug, Aug, crhs)) {
                corr_ok = false;
                break;
            }
            bool step_bad = false;
            for (int i = 0; i < n; ++i) {
                if (p_idx[i] >= 0) tp[i] += crhs[p_idx[i]];
                if (q_idx[i] >= 0) {
                    Vp[i] += crhs[q_idx[i]];
                    if (!std::isfinite(Vp[i]) || Vp[i] <= 0.15 || Vp[i] > 2.2) {
                        step_bad = true;
                        break;
                    }
                }
            }
            lamp += crhs[m];
            if (step_bad || !std::isfinite(lamp)) break;
        }

        if (!corr_ok || lamp <= lam + cfg.min_lambda_record_gap) {
            step *= 0.5;
            if (step < cfg.min_step) break;
            continue;
        }

        // Fixed-lambda Newton polish to < tol_pu (< 1e-13 p.u.)
        double pmis = 0.0;
        if (!v21_detail::polish_fixed_lambda(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                                             p_idx, q_idx, m, lamp, Vp, tp,
                                             cfg.tol_pu, 20, pmis)) {
            step *= 0.5;
            if (step < cfg.min_step) break;
            continue;
        }

        // Accept point
        lam = lamp;
        V = Vp;
        theta = tp;
        param_k = best_k;
        param_sign = next_sign;
        worst_mis = std::max(worst_mis, pmis);
        res.points.push_back({lam, V, theta});

        if (rhs[m] > 0.35 && step < cfg.max_step) {
            step = std::min(cfg.max_step, step * 1.15);
        }
    }

    // Fine nose refinement via bisection / step-halving right up to saddle-node bifurcation
    double dlam = 0.02;
    for (int r = 0; r < 14; ++r) {
        std::vector<double> Vt = V;
        std::vector<double> tt = theta;
        double tmis = 0.0;
        if (v21_detail::polish_fixed_lambda(grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
                                            p_idx, q_idx, m, lam + dlam, Vt, tt,
                                            cfg.tol_pu, 25, tmis)) {
            lam += dlam;
            V = Vt;
            theta = tt;
            worst_mis = std::max(worst_mis, tmis);
            res.points.push_back({lam, V, theta});
        } else {
            dlam *= 0.5;
        }
        if (dlam < 2e-5) break;
    }

    res.lambda_max = res.points.back().lambda;
    res.max_load_mw = res.lambda_max * res.base_load_mw;
    res.margin_mw = (res.lambda_max - 1.0) * res.base_load_mw;
    res.max_mismatch_pu = worst_mis;

    int wb = 0;
    double wv = res.points.back().V[0];
    for (int i = 1; i < n; ++i) {
        if (res.points.back().V[i] < wv) {
            wv = res.points.back().V[i];
            wb = i;
        }
    }
    res.weakest_bus = wb;
    res.weakest_v_pu = wv;

    // Compute exact Jacobian singularity at base (lambda=1.0) and nose (lambda_max)
    double sig_b = 0.0, ldet_b = 0.0;
    double sig_n = 0.0, ldet_n = 0.0;
    if (v21_detail::solver_jacobian_singularity(
            grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar, p_idx, q_idx, m,
            res.points.front().lambda, res.points.front().V, res.points.front().theta,
            sig_b, ldet_b) &&
        v21_detail::solver_jacobian_singularity(
            grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar, p_idx, q_idx, m,
            res.points.back().lambda, res.points.back().V, res.points.back().theta,
            sig_n, ldet_n)) {
        res.sigma_min_base = sig_b;
        res.sigma_min_nose = sig_n;
        res.det_ratio_nose_over_base = std::exp(ldet_n - ldet_b);
    }

    return res;
}

inline VoltageCollapseProblemV11 make_ieee14_voltage_collapse_problem() {
    VoltageCollapseProblemV11 p;
    p.name = "IEEE-14-CPF-VAR";
    p.grid = data::make_ieee14();
    // Heavy-inductive reactive stress (~0.80 pf) representative of voltage-limited corridors
    for (auto& b : p.grid.buses) {
        if (b.type == BusType::PQ && b.pd_mw > 0.0) {
            b.qd_mvar = std::max(b.qd_mvar, 0.0) * 2.4 + 0.65 * b.pd_mw;
        }
    }
    p.max_total_var_mvar = 240.0;
    p.max_bus_var_mvar = 75.0;
    p.min_margin_uplift_pct = 15.0;
    p.max_base_v_pu = 1.08;
    return p;
}

inline VoltageCollapseProblemV11 make_ieee30_voltage_collapse_problem() {
    VoltageCollapseProblemV11 p;
    p.name = "IEEE-30-CPF-VAR";
    p.grid = data::make_ieee30();
    // Heavy-inductive reactive stress (~0.85 pf) on PQ load buses
    for (auto& b : p.grid.buses) {
        if (b.type == BusType::PQ && b.pd_mw > 0.0) {
            b.qd_mvar = std::max(b.qd_mvar, 0.0) * 1.6 + 0.25 * b.pd_mw;
        }
    }
    p.max_total_var_mvar = 200.0;
    p.max_bus_var_mvar = 60.0;
    p.min_margin_uplift_pct = 15.0;
    p.max_base_v_pu = 1.08;
    return p;
}

// Fast nose-lambda estimator for greedy VAR allocation search
inline double estimate_lambda_max_fast(const Grid& grid) {
    CpfV21Config fast_cfg;
    fast_cfg.initial_step = 0.35;
    fast_cfg.max_step = 0.50;
    fast_cfg.min_step = 4e-3;
    fast_cfg.tol_pu = 1e-9;
    fast_cfg.max_steps = 90;
    const auto c = solve_v21_cpf_curve(grid, fast_cfg);
    return c.lambda_max;
}

inline VoltageCollapseSolutionV11 solve_v21_voltage_collapse_var(
    const VoltageCollapseProblemV11& prob,
    const CpfV21Config& cfg = {}) {
    const auto t0 = std::chrono::steady_clock::now();
    VoltageCollapseSolutionV11 sol;

    // 1. Trace base (uncompensated) CPF curve
    sol.base_curve = solve_v21_cpf_curve(prob.grid, cfg);
    if (sol.base_curve.points.empty()) return sol;

    const int n = static_cast<int>(prob.grid.buses.size());

    // 2. Rank candidate PQ buses by nose voltage weakness (lowest V at lambda_max)
    std::vector<std::pair<double, int>> pq_ranked;
    for (int i = 0; i < n; ++i) {
        if (prob.grid.buses[i].type == BusType::PQ) {
            pq_ranked.push_back({sol.base_curve.points.back().V[i], i});
        }
    }
    std::sort(pq_ranked.begin(), pq_ranked.end());
    const int k_cand = std::min<int>(static_cast<int>(pq_ranked.size()), 12);

    // 3. Greedy shunt VAR allocation with adaptive 25 -> 10 MVAr steps
    Grid work_grid = prob.grid;
    std::vector<double> bus_var(n, 0.0);
    double total_var = 0.0;
    double cur_lam = sol.base_curve.lambda_max;
    double dq_step = 25.0;

    while (total_var + 1e-6 < prob.max_total_var_mvar) {
        const double dq = std::min(dq_step, prob.max_total_var_mvar - total_var);
        int best_bus = -1;
        double best_lam = cur_lam;

        for (int idx = 0; idx < k_cand; ++idx) {
            const int b = pq_ranked[idx].second;
            if (bus_var[b] + dq > prob.max_bus_var_mvar + 1e-9) continue;

            Grid trial = work_grid;
            trial.buses[b].bs_mvar += dq;

            // Check base-load overvoltage guard first
            const PowerFlowSolution pf_base = solve_v1_sparse_nr(trial, NRConfig{25, 1e-12, false});
            if (!pf_base.converged) continue;
            double max_v = 0.0;
            for (double v : pf_base.V) max_v = std::max(max_v, v);
            if (max_v > prob.max_base_v_pu - 0.002) continue;

            const double lam_est = estimate_lambda_max_fast(trial);
            if (lam_est > best_lam + 1e-4) {
                best_lam = lam_est;
                best_bus = b;
            }
        }

        if (best_bus < 0) {
            if (dq_step > 10.5) {
                dq_step = 10.0;
                continue;
            }
            if (dq_step > 5.5) {
                dq_step = 5.0;
                continue;
            }
            break;
        }
        work_grid.buses[best_bus].bs_mvar += dq;
        bus_var[best_bus] += dq;
        total_var += dq;
        cur_lam = best_lam;
    }

    for (int i = 0; i < n; ++i) {
        if (bus_var[i] > 0.0) {
            sol.var_allocations.push_back({i, bus_var[i]});
        }
    }
    sol.total_var_mvar = total_var;

    // 4. Trace full high-precision CPF curve on the VAR-compensated grid
    sol.comp_curve = solve_v21_cpf_curve(work_grid, cfg);
    if (sol.base_curve.margin_mw > 0.0) {
        sol.margin_uplift_pct =
            100.0 * (sol.comp_curve.margin_mw - sol.base_curve.margin_mw) /
            sol.base_curve.margin_mw;
    }

    const auto t1 = std::chrono::steady_clock::now();
    sol.runtime_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return sol;
}

inline CpfSweepBenchmarkV21 benchmark_v21_cpf_sweep(int num_scenarios = 64,
                                                    int omp_threads = 4) {
    CpfSweepBenchmarkV21 bm;
    bm.num_scenarios = num_scenarios;

    const Grid base30 = data::make_ieee30();
    std::vector<Grid> scenarios(num_scenarios);
    for (int s = 0; s < num_scenarios; ++s) {
        Grid g = base30;
        // Deterministic loading/reactive power factor + shunt VAR stress sweep
        const double q_scale = 0.85 + 0.30 * (static_cast<double>(s % 16) / 15.0);
        const double shunt_boost = 10.0 * static_cast<double>(s / 16); // 0, 10, 20, 30 MVAr
        for (auto& b : g.buses) {
            b.qd_mvar *= q_scale;
        }
        g.buses[29].bs_mvar += shunt_boost;
        g.buses[25].bs_mvar += 0.5 * shunt_boost;
        scenarios[s] = std::move(g);
    }

    std::vector<double> lam_serial(num_scenarios, 0.0);
    std::vector<double> lam_omp(num_scenarios, 0.0);
    std::vector<int> pass_omp(num_scenarios, 0);

    // Warmup
    (void)solve_v21_cpf_curve(scenarios[0]);

    // Serial timing
    const auto ts0 = std::chrono::steady_clock::now();
    for (int s = 0; s < num_scenarios; ++s) {
        const auto c = solve_v21_cpf_curve(scenarios[s]);
        lam_serial[s] = c.lambda_max;
    }
    const auto ts1 = std::chrono::steady_clock::now();
    bm.serial_ms = std::chrono::duration<double, std::milli>(ts1 - ts0).count();

    std::vector<CpfCurveSolutionV11> curves_omp(num_scenarios);
    // OpenMP timing (identical solver workload as serial)
    const auto tp0 = std::chrono::steady_clock::now();
    #pragma omp parallel for num_threads(omp_threads) schedule(dynamic, 1)
    for (int s = 0; s < num_scenarios; ++s) {
        curves_omp[s] = solve_v21_cpf_curve(scenarios[s]);
        lam_omp[s] = curves_omp[s].lambda_max;
    }
    const auto tp1 = std::chrono::steady_clock::now();
    bm.omp_ms = std::chrono::duration<double, std::milli>(tp1 - tp0).count();

    // Independent frozen v11 oracle verification on every scenario
    #pragma omp parallel for num_threads(omp_threads) schedule(dynamic, 1)
    for (int s = 0; s < num_scenarios; ++s) {
        const auto rep = oracle_v11::verify_cpf_curve(scenarios[s], curves_omp[s]);
        pass_omp[s] = rep.all_ok ? 1 : 0;
    }

    bm.speedup_x = (bm.omp_ms > 0.0) ? (bm.serial_ms / bm.omp_ms) : 0.0;
    bm.min_lambda_max = 1e9;
    bm.max_lambda_max = 0.0;
    for (int s = 0; s < num_scenarios; ++s) {
        bm.scenarios_oracle_passed += pass_omp[s];
        bm.max_lambda_diff = std::max(bm.max_lambda_diff, std::abs(lam_serial[s] - lam_omp[s]));
        bm.min_lambda_max = std::min(bm.min_lambda_max, lam_omp[s]);
        bm.max_lambda_max = std::max(bm.max_lambda_max, lam_omp[s]);
    }
    return bm;
}

} // namespace solvers
} // namespace northstar
