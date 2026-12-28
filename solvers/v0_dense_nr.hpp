#pragma once

// ============================================================================
// NorthStar-Grid v1.0.0 — v0_dense_nr.hpp
// Scalar Dense Newton-Raphson AC Power Flow Baseline
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace northstar {
namespace solvers {

struct NRConfig {
    int max_iter = 30;
    double tol_pu = 1e-11;
    bool warm_start = false;
};

// Solve dense linear system A * x = b via partial-pivoting Gaussian elimination
inline bool solve_dense_lu(int m, std::vector<double>& A, std::vector<double>& b,
                           std::vector<double>& x) {
    x.assign(m, 0.0);
    for (int k = 0; k < m; ++k) {
        int piv = k;
        double max_val = std::abs(A[static_cast<size_t>(k) * m + k]);
        for (int i = k + 1; i < m; ++i) {
            double v = std::abs(A[static_cast<size_t>(i) * m + k]);
            if (v > max_val) {
                max_val = v;
                piv = i;
            }
        }
        if (max_val < 1e-15 || !std::isfinite(max_val)) return false;
        if (piv != k) {
            for (int j = k; j < m; ++j) {
                std::swap(A[static_cast<size_t>(k) * m + j],
                          A[static_cast<size_t>(piv) * m + j]);
            }
            std::swap(b[k], b[piv]);
        }
        const double inv_diag = 1.0 / A[static_cast<size_t>(k) * m + k];
        for (int i = k + 1; i < m; ++i) {
            const double factor = A[static_cast<size_t>(i) * m + k] * inv_diag;
            if (factor == 0.0) continue;
            A[static_cast<size_t>(i) * m + k] = 0.0;
            double* row_i = &A[static_cast<size_t>(i) * m];
            const double* row_k = &A[static_cast<size_t>(k) * m];
            for (int j = k + 1; j < m; ++j) {
                row_i[j] -= factor * row_k[j];
            }
            b[i] -= factor * b[k];
        }
    }
    for (int i = m - 1; i >= 0; --i) {
        double sum = b[i];
        const double* row_i = &A[static_cast<size_t>(i) * m];
        for (int j = i + 1; j < m; ++j) {
            sum -= row_i[j] * x[j];
        }
        x[i] = sum / row_i[i];
        if (!std::isfinite(x[i])) return false;
    }
    return true;
}

inline PowerFlowSolution solve_v0_dense_nr(const Grid& grid,
                                           const NRConfig& cfg = NRConfig{},
                                           const PowerFlowSolution* init = nullptr) {
    const int n = static_cast<int>(grid.buses.size());
    PowerFlowSolution sol;
    sol.V.resize(n);
    sol.theta.resize(n);

    if (cfg.warm_start && init && static_cast<int>(init->V.size()) == n &&
        static_cast<int>(init->theta.size()) == n) {
        sol.V = init->V;
        sol.theta = init->theta;
    } else {
        for (int i = 0; i < n; ++i) {
            sol.V[i] = grid.buses[i].v_init;
            sol.theta[i] = grid.buses[i].va_init;
        }
    }

    // Build dense Y_bus
    std::vector<double> G, B;
    oracle::build_ybus_dense(grid, G, B);

    // Specified injections
    std::vector<double> P_spec(n, 0.0), Q_spec(n, 0.0);
    for (int i = 0; i < n; ++i) {
        P_spec[i] = -grid.buses[i].pd_mw / grid.base_mva;
        Q_spec[i] = -grid.buses[i].qd_mvar / grid.base_mva;
    }
    for (const auto& gen : grid.gens) {
        if (!gen.in_service) continue;
        P_spec[gen.bus] += gen.pg_mw / grid.base_mva;
        Q_spec[gen.bus] += gen.qg_mvar / grid.base_mva;
        if (grid.buses[gen.bus].type != BusType::PQ) {
            sol.V[gen.bus] = gen.vg_pu;
        }
    }

    // Variable index mapping: non-slack buses for theta, PQ buses for V
    std::vector<int> non_slack;
    std::vector<int> pq_buses;
    std::vector<int> p_idx(n, -1), q_idx(n, -1);
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type != BusType::SLACK) {
            p_idx[i] = static_cast<int>(non_slack.size());
            non_slack.push_back(i);
        }
        if (grid.buses[i].type == BusType::PQ) {
            q_idx[i] = static_cast<int>(pq_buses.size());
            pq_buses.push_back(i);
        }
    }
    const int np = static_cast<int>(non_slack.size());
    const int nq = static_cast<int>(pq_buses.size());
    const int m = np + nq;

    std::vector<double> P_calc(n), Q_calc(n);
    std::vector<double> J(static_cast<size_t>(m) * m);
    std::vector<double> rhs(m), dx(m);

    for (int iter = 0; iter < cfg.max_iter; ++iter) {
        // Compute P_calc, Q_calc
        for (int i = 0; i < n; ++i) {
            double pi = 0.0, qi = 0.0;
            const double vi = sol.V[i];
            const double ti = sol.theta[i];
            const size_t row = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[row + j];
                const double bij = B[row + j];
                if (gij == 0.0 && bij == 0.0) continue;
                const double dt = ti - sol.theta[j];
                const double c = std::cos(dt);
                const double s = std::sin(dt);
                const double vivj = vi * sol.V[j];
                pi += vivj * (gij * c + bij * s);
                qi += vivj * (gij * s - bij * c);
            }
            P_calc[i] = pi;
            Q_calc[i] = qi;
        }

        // Mismatch vector
        double max_mis = 0.0;
        for (int k = 0; k < np; ++k) {
            int i = non_slack[k];
            rhs[k] = P_spec[i] - P_calc[i];
            max_mis = std::max(max_mis, std::abs(rhs[k]));
        }
        for (int k = 0; k < nq; ++k) {
            int i = pq_buses[k];
            rhs[np + k] = Q_spec[i] - Q_calc[i];
            max_mis = std::max(max_mis, std::abs(rhs[np + k]));
        }

        if (max_mis < cfg.tol_pu) {
            sol.converged = true;
            sol.iterations = iter;
            return sol;
        }

        // Assemble dense Jacobian
        std::fill(J.begin(), J.end(), 0.0);
        for (int k = 0; k < np; ++k) {
            const int i = non_slack[k];
            const double vi = sol.V[i];
            const double ti = sol.theta[i];
            const size_t yrow = static_cast<size_t>(i) * n;
            const size_t jrow_p = static_cast<size_t>(k) * m;
            const int qi_pos = q_idx[i];
            const size_t jrow_q = (qi_pos >= 0) ? static_cast<size_t>(np + qi_pos) * m : 0;

            for (int j = 0; j < n; ++j) {
                const double gij = G[yrow + j];
                const double bij = B[yrow + j];
                if (gij == 0.0 && bij == 0.0) continue;

                const int pj = p_idx[j];
                const int qj = q_idx[j];

                if (i == j) {
                    J[jrow_p + k] = -Q_calc[i] - bij * vi * vi;
                    if (qi_pos >= 0) {
                        J[jrow_p + np + qi_pos] = P_calc[i] / vi + gij * vi;
                        J[jrow_q + k] = P_calc[i] - gij * vi * vi;
                        J[jrow_q + np + qi_pos] = Q_calc[i] / vi - bij * vi;
                    }
                } else {
                    const double dt = ti - sol.theta[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = sol.V[j];
                    const double gc_bs = gij * c + bij * s;
                    const double gs_bc = gij * s - bij * c;

                    if (pj >= 0) {
                        J[jrow_p + pj] = vi * vj * gs_bc;
                        if (qi_pos >= 0) {
                            J[jrow_q + pj] = -vi * vj * gc_bs;
                        }
                    }
                    if (qj >= 0) {
                        J[jrow_p + np + qj] = vi * gc_bs;
                        if (qi_pos >= 0) {
                            J[jrow_q + np + qj] = vi * gs_bc;
                        }
                    }
                }
            }
        }

        if (!solve_dense_lu(m, J, rhs, dx)) {
            sol.converged = false;
            sol.iterations = iter;
            return sol;
        }

        // Damped step if huge jump
        double max_step = 0.0;
        for (int k = 0; k < m; ++k) max_step = std::max(max_step, std::abs(dx[k]));
        double alpha = (max_step > 0.5) ? (0.5 / max_step) : 1.0;

        for (int k = 0; k < np; ++k) sol.theta[non_slack[k]] += alpha * dx[k];
        for (int k = 0; k < nq; ++k) {
            sol.V[pq_buses[k]] = std::clamp(sol.V[pq_buses[k]] + alpha * dx[np + k], 0.5, 1.5);
        }
    }

    sol.converged = false;
    sol.iterations = cfg.max_iter;
    return sol;
}

} // namespace solvers
} // namespace northstar
