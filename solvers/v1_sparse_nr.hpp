#pragma once

// ============================================================================
// NorthStar-Grid v1.0.0 — v1_sparse_nr.hpp
// Flat-Buffer CSR Sparse Y_bus + Bus-Interleaved CSR Sparse Jacobian
// + Sparse Left-Looking Pivoted LU (Zero Inner Heap Allocations)
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "v0_dense_nr.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <utility>
#include <vector>

namespace northstar {
namespace solvers {

struct SparseYBus {
    int n = 0;
    std::vector<int> row_ptr;
    std::vector<int> col_idx;
    std::vector<double> G;
    std::vector<double> B;

    static SparseYBus build(const Grid& grid) {
        SparseYBus y;
        const int n = static_cast<int>(grid.buses.size());
        y.n = n;

        std::vector<int> deg(n, 1);
        for (const auto& br : grid.branches) {
            if (!br.in_service) continue;
            deg[br.from] += 2;
            deg[br.to] += 2;
        }
        std::vector<int> off(n + 1, 0);
        for (int i = 0; i < n; ++i) off[i + 1] = off[i] + deg[i];
        const int total_raw = off[n];

        std::vector<int> raw_col(total_raw);
        std::vector<double> raw_g(total_raw), raw_b(total_raw);
        std::vector<int> cur = off;

        for (int i = 0; i < n; ++i) {
            int pos = cur[i]++;
            raw_col[pos] = i;
            raw_g[pos] = grid.buses[i].gs_mw / grid.base_mva;
            raw_b[pos] = grid.buses[i].bs_mvar / grid.base_mva;
        }

        for (const auto& br : grid.branches) {
            if (!br.in_service) continue;
            const int f = br.from;
            const int t = br.to;
            const double denom = br.r * br.r + br.x * br.x;
            const double gs = br.r / denom;
            const double bs = -br.x / denom;
            const double bsh = 0.5 * br.b;

            const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
            const double a2 = tap_mag * tap_mag;
            const double cs = std::cos(br.shift_rad);
            const double sn = std::sin(br.shift_rad);
            const double inv_tap = 1.0 / tap_mag;

            {
                int p = cur[f]++;
                raw_col[p] = f;
                raw_g[p] = gs / a2;
                raw_b[p] = (bs + bsh) / a2;
            }
            {
                int p = cur[f]++;
                raw_col[p] = t;
                raw_g[p] = -(gs * cs - bs * sn) * inv_tap;
                raw_b[p] = -(gs * sn + bs * cs) * inv_tap;
            }
            {
                int p = cur[t]++;
                raw_col[p] = f;
                raw_g[p] = -(gs * cs + bs * sn) * inv_tap;
                raw_b[p] = -(bs * cs - gs * sn) * inv_tap;
            }
            {
                int p = cur[t]++;
                raw_col[p] = t;
                raw_g[p] = gs;
                raw_b[p] = bs + bsh;
            }
        }

        y.row_ptr.assign(n + 1, 0);
        y.col_idx.reserve(total_raw);
        y.G.reserve(total_raw);
        y.B.reserve(total_raw);

        std::vector<int> order;
        order.reserve(32);
        for (int i = 0; i < n; ++i) {
            const int start = off[i];
            const int end = cur[i];
            const int len = end - start;
            order.resize(len);
            for (int k = 0; k < len; ++k) order[k] = start + k;
            std::sort(order.begin(), order.end(),
                      [&](int a, int b) { return raw_col[a] < raw_col[b]; });

            y.row_ptr[i] = static_cast<int>(y.col_idx.size());
            for (int k = 0; k < len; ++k) {
                const int idx = order[k];
                const int c = raw_col[idx];
                if (static_cast<int>(y.col_idx.size()) > y.row_ptr[i] && y.col_idx.back() == c) {
                    y.G.back() += raw_g[idx];
                    y.B.back() += raw_b[idx];
                } else {
                    y.col_idx.push_back(c);
                    y.G.push_back(raw_g[idx]);
                    y.B.push_back(raw_b[idx]);
                }
            }
        }
        y.row_ptr[n] = static_cast<int>(y.col_idx.size());
        return y;
    }
};

// Bus-interleaved variable ordering: [theta_i, V_i] adjacent per bus -> minimal LU fill-in
struct InterleavedVarMap {
    int m = 0;
    std::vector<int> p_var; // bus -> var index for theta (-1 for slack)
    std::vector<int> q_var; // bus -> var index for V (-1 for slack/PV)
    std::vector<int> var_bus;
    std::vector<uint8_t> var_is_q;

    static InterleavedVarMap build(const Grid& grid) {
        InterleavedVarMap vm;
        const int n = static_cast<int>(grid.buses.size());
        vm.p_var.assign(n, -1);
        vm.q_var.assign(n, -1);
        vm.var_bus.reserve(2 * n);
        vm.var_is_q.reserve(2 * n);

        for (int i = 0; i < n; ++i) {
            if (grid.buses[i].type != BusType::SLACK) {
                vm.p_var[i] = static_cast<int>(vm.var_bus.size());
                vm.var_bus.push_back(i);
                vm.var_is_q.push_back(0);
            }
            if (grid.buses[i].type == BusType::PQ) {
                vm.q_var[i] = static_cast<int>(vm.var_bus.size());
                vm.var_bus.push_back(i);
                vm.var_is_q.push_back(1);
            }
        }
        vm.m = static_cast<int>(vm.var_bus.size());
        return vm;
    }
};

struct SparseCSR {
    int m = 0;
    std::vector<int> row_ptr;
    std::vector<int> col_idx;
    std::vector<double> val;
};

// Flat-buffer Left-Looking Sparse Pivoted LU (zero heap allocs in inner loop)
struct SparseLUFactor {
    int m = 0;
    std::vector<int> piv_row;
    std::vector<double> U_diag;

    std::vector<int> U_col_ptr;
    std::vector<int> U_row_idx;
    std::vector<double> U_val;

    std::vector<int> L_col_ptr;
    std::vector<int> L_row_idx;
    std::vector<double> L_val;

    // Reusable scratch workspaces
    std::vector<int> csc_ptr;
    std::vector<int> csc_row;
    std::vector<double> csc_val;
    std::vector<int> csc_cur;
    std::vector<int> pinv;
    std::vector<int> stamp;
    std::vector<int> nz_rows;
    std::vector<double> x;

    bool factorize_csr(const SparseCSR& A) {
        m = A.m;
        const int nnz = static_cast<int>(A.val.size());

        csc_ptr.assign(m + 1, 0);
        for (int idx = 0; idx < nnz; ++idx) {
            if (A.val[idx] != 0.0) csc_ptr[A.col_idx[idx] + 1]++;
        }
        for (int j = 0; j < m; ++j) csc_ptr[j + 1] += csc_ptr[j];
        csc_row.resize(csc_ptr[m]);
        csc_val.resize(csc_ptr[m]);
        csc_cur = csc_ptr;
        for (int r = 0; r < m; ++r) {
            for (int idx = A.row_ptr[r]; idx < A.row_ptr[r + 1]; ++idx) {
                if (A.val[idx] != 0.0) {
                    const int pos = csc_cur[A.col_idx[idx]]++;
                    csc_row[pos] = r;
                    csc_val[pos] = A.val[idx];
                }
            }
        }

        piv_row.assign(m, -1);
        U_diag.assign(m, 0.0);
        U_col_ptr.assign(m + 1, 0);
        L_col_ptr.assign(m + 1, 0);
        U_row_idx.clear(); U_val.clear();
        L_row_idx.clear(); L_val.clear();
        if (static_cast<int>(U_row_idx.capacity()) < nnz * 4) {
            U_row_idx.reserve(nnz * 4);
            U_val.reserve(nnz * 4);
            L_row_idx.reserve(nnz * 4);
            L_val.reserve(nnz * 4);
        }

        pinv.assign(m, -1);
        stamp.assign(m, -1);
        x.assign(m, 0.0);
        nz_rows.reserve(m);

        for (int k = 0; k < m; ++k) {
            nz_rows.clear();
            int min_piv_step = k;

            for (int p = csc_ptr[k]; p < csc_ptr[k + 1]; ++p) {
                const int r = csc_row[p];
                if (stamp[r] != k) {
                    stamp[r] = k;
                    nz_rows.push_back(r);
                }
                x[r] += csc_val[p];
                if (pinv[r] >= 0 && pinv[r] < min_piv_step) {
                    min_piv_step = pinv[r];
                }
            }

            U_col_ptr[k] = static_cast<int>(U_row_idx.size());
            for (int j = min_piv_step; j < k; ++j) {
                const int pr = piv_row[j];
                if (stamp[pr] != k) continue;
                const double xj = x[pr];
                x[pr] = 0.0;
                if (xj == 0.0) continue;

                U_row_idx.push_back(j);
                U_val.push_back(xj);

                const int l_start = L_col_ptr[j];
                const int l_end = L_col_ptr[j + 1];
                for (int lp = l_start; lp < l_end; ++lp) {
                    const int orig_r = L_row_idx[lp];
                    if (stamp[orig_r] != k) {
                        stamp[orig_r] = k;
                        nz_rows.push_back(orig_r);
                    }
                    x[orig_r] -= L_val[lp] * xj;
                }
            }

            int best_r = -1;
            double best_abs = 0.0;
            for (int r : nz_rows) {
                if (pinv[r] == -1) {
                    const double av = std::abs(x[r]);
                    if (av > best_abs) {
                        best_abs = av;
                        best_r = r;
                    }
                }
            }
            if (best_r < 0 || best_abs < 1e-15 || !std::isfinite(best_abs)) {
                return false;
            }

            const double piv_val = x[best_r];
            piv_row[k] = best_r;
            pinv[best_r] = k;
            U_diag[k] = piv_val;
            x[best_r] = 0.0;

            L_col_ptr[k] = static_cast<int>(L_row_idx.size());
            const double inv_piv = 1.0 / piv_val;
            for (int r : nz_rows) {
                const double xr = x[r];
                x[r] = 0.0;
                if (pinv[r] == -1 && xr != 0.0) {
                    const double lv = xr * inv_piv;
                    if (std::abs(lv) > 1e-18) {
                        L_row_idx.push_back(r);
                        L_val.push_back(lv);
                    }
                }
            }
            L_col_ptr[k + 1] = static_cast<int>(L_row_idx.size());
        }
        U_col_ptr[m] = static_cast<int>(U_row_idx.size());
        L_col_ptr[m] = static_cast<int>(L_row_idx.size());
        return true;
    }

    bool solve(const std::vector<double>& b, std::vector<double>& sol) const {
        std::vector<double> y = b;
        std::vector<double> z(m, 0.0);
        for (int j = 0; j < m; ++j) {
            const double yj = y[piv_row[j]];
            z[j] = yj;
            if (yj != 0.0) {
                for (int lp = L_col_ptr[j]; lp < L_col_ptr[j + 1]; ++lp) {
                    y[L_row_idx[lp]] -= L_val[lp] * yj;
                }
            }
        }
        sol.assign(m, 0.0);
        for (int k = m - 1; k >= 0; --k) {
            const double xk = z[k] / U_diag[k];
            if (!std::isfinite(xk)) return false;
            sol[k] = xk;
            if (xk != 0.0) {
                for (int up = U_col_ptr[k]; up < U_col_ptr[k + 1]; ++up) {
                    z[U_row_idx[up]] -= U_val[up] * xk;
                }
            }
        }
        return true;
    }

    bool solve_transpose(const std::vector<double>& g, std::vector<double>& w) const {
        std::vector<double> z(m, 0.0);
        for (int k = 0; k < m; ++k) {
            double sum = g[k];
            for (int up = U_col_ptr[k]; up < U_col_ptr[k + 1]; ++up) {
                sum -= U_val[up] * z[U_row_idx[up]];
            }
            z[k] = sum / U_diag[k];
            if (!std::isfinite(z[k])) return false;
        }
        w.assign(m, 0.0);
        for (int j = m - 1; j >= 0; --j) {
            double sum = z[j];
            for (int lp = L_col_ptr[j]; lp < L_col_ptr[j + 1]; ++lp) {
                sum -= L_val[lp] * w[L_row_idx[lp]];
            }
            w[piv_row[j]] = sum;
            if (!std::isfinite(sum)) return false;
        }
        return true;
    }
};

inline void build_sparse_jacobian_interleaved(const SparseYBus& ybus,
                                              const InterleavedVarMap& vm,
                                              const std::vector<double>& V,
                                              const std::vector<double>& theta,
                                              const std::vector<double>& P_calc,
                                              const std::vector<double>& Q_calc,
                                              SparseCSR& J) {
    const int m = vm.m;
    J.m = m;
    J.row_ptr.resize(m + 1);
    J.col_idx.clear();
    J.val.clear();
    const int est_nnz = static_cast<int>(ybus.col_idx.size()) * 4;
    if (static_cast<int>(J.col_idx.capacity()) < est_nnz) {
        J.col_idx.reserve(est_nnz);
        J.val.reserve(est_nnz);
    }

    for (int row = 0; row < m; ++row) {
        const int i = vm.var_bus[row];
        const bool is_q = (vm.var_is_q[row] != 0);
        const double vi = V[i];
        const double ti = theta[i];
        J.row_ptr[row] = static_cast<int>(J.col_idx.size());

        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            const double gij = ybus.G[idx];
            const double bij = ybus.B[idx];
            const int pj = vm.p_var[j];
            const int qj = vm.q_var[j];

            if (!is_q) {
                if (i == j) {
                    J.col_idx.push_back(pj);
                    J.val.push_back(-Q_calc[i] - bij * vi * vi);
                    if (qj >= 0) {
                        J.col_idx.push_back(qj);
                        J.val.push_back(P_calc[i] / vi + gij * vi);
                    }
                } else {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = V[j];
                    if (pj >= 0) {
                        J.col_idx.push_back(pj);
                        J.val.push_back(vi * vj * (gij * s - bij * c));
                    }
                    if (qj >= 0) {
                        J.col_idx.push_back(qj);
                        J.val.push_back(vi * (gij * c + bij * s));
                    }
                }
            } else {
                if (i == j) {
                    if (pj >= 0) {
                        J.col_idx.push_back(pj);
                        J.val.push_back(P_calc[i] - gij * vi * vi);
                    }
                    J.col_idx.push_back(qj);
                    J.val.push_back(Q_calc[i] / vi - bij * vi);
                } else {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = V[j];
                    if (pj >= 0) {
                        J.col_idx.push_back(pj);
                        J.val.push_back(-vi * vj * (gij * c + bij * s));
                    }
                    if (qj >= 0) {
                        J.col_idx.push_back(qj);
                        J.val.push_back(vi * (gij * s - bij * c));
                    }
                }
            }
        }
    }
    J.row_ptr[m] = static_cast<int>(J.col_idx.size());
}

inline void eval_pq_sparse(const SparseYBus& ybus,
                           const std::vector<double>& V,
                           const std::vector<double>& theta,
                           std::vector<double>& P_calc,
                           std::vector<double>& Q_calc) {
    const int n = ybus.n;
    P_calc.resize(n);
    Q_calc.resize(n);
    for (int i = 0; i < n; ++i) {
        double pi = 0.0, qi = 0.0;
        const double vi = V[i];
        const double ti = theta[i];
        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            const double dt = ti - theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vivj = vi * V[j];
            const double gij = ybus.G[idx];
            const double bij = ybus.B[idx];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }
        P_calc[i] = pi;
        Q_calc[i] = qi;
    }
}

inline PowerFlowSolution solve_v1_sparse_nr_with_ybus(
    const Grid& grid,
    const SparseYBus& ybus,
    const NRConfig& cfg = NRConfig{},
    const PowerFlowSolution* init = nullptr,
    SparseLUFactor* out_last_lu = nullptr) {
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

    auto vm = InterleavedVarMap::build(grid);
    const int m = vm.m;

    std::vector<double> P_calc(n), Q_calc(n), rhs(m), dx(m);
    SparseCSR J;
    SparseLUFactor lu;

    for (int iter = 0; iter < cfg.max_iter; ++iter) {
        eval_pq_sparse(ybus, sol.V, sol.theta, P_calc, Q_calc);

        double max_mis = 0.0;
        for (int r = 0; r < m; ++r) {
            const int i = vm.var_bus[r];
            rhs[r] = vm.var_is_q[r] ? (Q_spec[i] - Q_calc[i]) : (P_spec[i] - P_calc[i]);
            max_mis = std::max(max_mis, std::abs(rhs[r]));
        }

        if (max_mis < cfg.tol_pu) {
            if (out_last_lu != nullptr) {
                build_sparse_jacobian_interleaved(ybus, vm, sol.V, sol.theta, P_calc, Q_calc, J);
                out_last_lu->factorize_csr(J);
            }
            sol.converged = true;
            sol.iterations = iter;
            return sol;
        }

        build_sparse_jacobian_interleaved(ybus, vm, sol.V, sol.theta, P_calc, Q_calc, J);
        if (!lu.factorize_csr(J) || !lu.solve(rhs, dx)) {
            sol.converged = false;
            sol.iterations = iter;
            return sol;
        }

        double max_step = 0.0;
        for (int k = 0; k < m; ++k) max_step = std::max(max_step, std::abs(dx[k]));
        double alpha = (max_step > 0.5) ? (0.5 / max_step) : 1.0;

        for (int r = 0; r < m; ++r) {
            const int i = vm.var_bus[r];
            if (vm.var_is_q[r]) {
                sol.V[i] = std::clamp(sol.V[i] + alpha * dx[r], 0.5, 1.5);
            } else {
                sol.theta[i] += alpha * dx[r];
            }
        }
    }

    sol.converged = false;
    sol.iterations = cfg.max_iter;
    return sol;
}

inline PowerFlowSolution solve_v1_sparse_nr(const Grid& grid,
                                            const NRConfig& cfg = NRConfig{},
                                            const PowerFlowSolution* init = nullptr) {
    auto ybus = SparseYBus::build(grid);
    return solve_v1_sparse_nr_with_ybus(grid, ybus, cfg, init, nullptr);
}

} // namespace solvers
} // namespace northstar
