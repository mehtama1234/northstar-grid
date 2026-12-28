#pragma once

// ============================================================================
// NorthStar-Grid v2.0.0 — v2_rcm_sparse_pf.hpp
// Reverse Cuthill-McKee (RCM) Fill-Reducing Bus Ordering
//   + Threshold-Pivoted Left-Looking Sparse LU (Diagonal-Preferred)
//   + AVX2 Residual/Step Scans + Adaptive OpenMP Parallel Assembly
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "v0_dense_nr.hpp"
#include "v1_sparse_nr.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <immintrin.h>
#include <omp.h>
#include <queue>
#include <vector>

namespace northstar {
namespace solvers {

struct RCMOrdering {
    std::vector<int> order;     // new_pos -> old_bus
    std::vector<int> inv_order; // old_bus -> new_pos
    int bandwidth_before = 0;
    int bandwidth_after = 0;
};

struct RCMStats {
    int bandwidth_before = 0;
    int bandwidth_after = 0;
    int lu_nnz = 0;
    int jac_nnz = 0;
};

// Compute George-Liu pseudo-peripheral node + Reverse Cuthill-McKee ordering
inline RCMOrdering compute_rcm_ordering(const SparseYBus& ybus) {
    const int n = ybus.n;
    RCMOrdering rcm;
    rcm.order.reserve(n);
    rcm.inv_order.assign(n, -1);

    // Build symmetric adjacency list (excluding diagonal) and measure original bandwidth
    std::vector<std::vector<int>> adj(n);
    int bw_before = 0;
    for (int i = 0; i < n; ++i) {
        adj[i].reserve(static_cast<size_t>(ybus.row_ptr[i + 1] - ybus.row_ptr[i]));
        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            if (j != i) {
                adj[i].push_back(j);
                bw_before = std::max(bw_before, std::abs(i - j));
            }
        }
    }
    rcm.bandwidth_before = bw_before;

    // Sort adjacency lists by ascending degree for Cuthill-McKee
    for (int i = 0; i < n; ++i) {
        std::sort(adj[i].begin(), adj[i].end(), [&](int a, int b) {
            if (adj[a].size() != adj[b].size()) return adj[a].size() < adj[b].size();
            return a < b;
        });
    }

    std::vector<uint8_t> visited(n, 0);
    std::vector<int> dist(n, -1);
    std::vector<int> bfs_q;
    bfs_q.reserve(n);

    auto find_pseudo_peripheral = [&](int start) -> int {
        int cur = start;
        int best_depth = -1;
        for (int pass = 0; pass < 6; ++pass) {
            bfs_q.clear();
            bfs_q.push_back(cur);
            dist[cur] = 0;
            size_t head = 0;
            int max_d = 0;
            while (head < bfs_q.size()) {
                int u = bfs_q[head++];
                int du = dist[u];
                if (du > max_d) max_d = du;
                for (int v : adj[u]) {
                    if (!visited[v] && dist[v] == -1) {
                        dist[v] = du + 1;
                        bfs_q.push_back(v);
                    }
                }
            }
            // Pick minimum-degree node at max_d
            int next_node = cur;
            size_t best_deg = static_cast<size_t>(-1);
            for (int u : bfs_q) {
                if (dist[u] == max_d && adj[u].size() < best_deg) {
                    best_deg = adj[u].size();
                    next_node = u;
                }
                dist[u] = -1;
            }
            if (max_d <= best_depth) break;
            best_depth = max_d;
            cur = next_node;
        }
        return cur;
    };

    std::vector<int> comp_order;
    comp_order.reserve(n);

    for (int seed = 0; seed < n; ++seed) {
        if (visited[seed]) continue;
        // Find minimum-degree unvisited seed in this component via quick scan
        int start = find_pseudo_peripheral(seed);

        comp_order.clear();
        visited[start] = 1;
        comp_order.push_back(start);
        size_t head = 0;
        while (head < comp_order.size()) {
            int u = comp_order[head++];
            for (int v : adj[u]) {
                if (!visited[v]) {
                    visited[v] = 1;
                    comp_order.push_back(v);
                }
            }
        }
        // Reverse Cuthill-McKee
        std::reverse(comp_order.begin(), comp_order.end());
        for (int u : comp_order) {
            rcm.inv_order[u] = static_cast<int>(rcm.order.size());
            rcm.order.push_back(u);
        }
    }

    int bw_after = 0;
    for (int i = 0; i < n; ++i) {
        const int pi = rcm.inv_order[i];
        for (int j : adj[i]) {
            bw_after = std::max(bw_after, std::abs(pi - rcm.inv_order[j]));
        }
    }
    rcm.bandwidth_after = bw_after;
    return rcm;
}

// Build bus-interleaved variable map in RCM bus order
inline InterleavedVarMap build_rcm_var_map(const Grid& grid, const RCMOrdering& rcm) {
    InterleavedVarMap vm;
    const int n = static_cast<int>(grid.buses.size());
    vm.p_var.assign(n, -1);
    vm.q_var.assign(n, -1);
    vm.var_bus.reserve(2 * n);
    vm.var_is_q.reserve(2 * n);

    for (int pos = 0; pos < n; ++pos) {
        const int i = rcm.order[pos];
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

// Threshold-Pivoted Left-Looking Sparse LU (Diagonal-Preferred to Preserve RCM Band)
struct RCMSparseLU {
    int m = 0;
    int last_lu_nnz = 0;
    std::vector<int> piv_row;
    std::vector<double> U_diag;

    std::vector<int> U_col_ptr;
    std::vector<int> U_row_idx;
    std::vector<double> U_val;

    std::vector<int> L_col_ptr;
    std::vector<int> L_row_idx;
    std::vector<double> L_val;

    // Reusable scratch workspaces (zero inner-loop allocations)
    std::vector<int> csc_ptr;
    std::vector<int> csc_row;
    std::vector<double> csc_val;
    std::vector<int> csc_cur;
    std::vector<int> pinv;
    std::vector<int> stamp;
    std::vector<int> nz_rows;
    std::vector<double> x;
    std::vector<double> y_buf;
    std::vector<double> z_buf;

    bool factorize_csr(const SparseCSR& A, double pivot_tol = 0.05) {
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

            // Diagonal-preferred threshold pivoting to preserve RCM band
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
            // Prefer natural diagonal row k if well-conditioned relative to max column entry
            if (pinv[k] == -1 && stamp[k] == k) {
                const double diag_abs = std::abs(x[k]);
                if (diag_abs >= pivot_tol * best_abs && diag_abs >= 1e-12) {
                    best_r = k;
                }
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
        last_lu_nnz = static_cast<int>(L_val.size() + U_val.size()) + m;
        return true;
    }

    bool solve(const std::vector<double>& b, std::vector<double>& sol) {
        y_buf.assign(b.begin(), b.end());
        z_buf.assign(m, 0.0);
        for (int j = 0; j < m; ++j) {
            const double yj = y_buf[piv_row[j]];
            z_buf[j] = yj;
            if (yj != 0.0) {
                for (int lp = L_col_ptr[j]; lp < L_col_ptr[j + 1]; ++lp) {
                    y_buf[L_row_idx[lp]] -= L_val[lp] * yj;
                }
            }
        }
        sol.assign(m, 0.0);
        for (int k = m - 1; k >= 0; --k) {
            const double xk = z_buf[k] / U_diag[k];
            if (!std::isfinite(xk)) return false;
            sol[k] = xk;
            if (xk != 0.0) {
                for (int up = U_col_ptr[k]; up < U_col_ptr[k + 1]; ++up) {
                    z_buf[U_row_idx[up]] -= U_val[up] * xk;
                }
            }
        }
        return true;
    }
};

// AVX2 4-wide max-abs reduction for residual / Newton step infinity norm
inline double avx2_max_abs(const std::vector<double>& v) {
    const int n = static_cast<int>(v.size());
    const __m256d sign_mask = _mm256_set1_pd(-0.0);
    __m256d vmax = _mm256_setzero_pd();
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m256d x = _mm256_loadu_pd(&v[i]);
        __m256d ax = _mm256_andnot_pd(sign_mask, x);
        vmax = _mm256_max_pd(vmax, ax);
    }
    alignas(32) double buf[4];
    _mm256_store_pd(buf, vmax);
    double mx = std::max({buf[0], buf[1], buf[2], buf[3]});
    for (; i < n; ++i) {
        mx = std::max(mx, std::abs(v[i]));
    }
    return mx;
}

// Adaptive OpenMP sparse P/Q evaluation (parallelized for large grids n >= 256)
inline void eval_pq_sparse_v2(const SparseYBus& ybus,
                              const std::vector<double>& V,
                              const std::vector<double>& theta,
                              std::vector<double>& P_calc,
                              std::vector<double>& Q_calc,
                              int num_threads) {
    const int n = ybus.n;
    P_calc.resize(n);
    Q_calc.resize(n);

    if (n >= 4096 && num_threads > 1) {
        #pragma omp parallel for num_threads(num_threads) schedule(static)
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
    } else {
        eval_pq_sparse(ybus, V, theta, P_calc, Q_calc);
    }
}

// Adaptive OpenMP sparse Jacobian assembly using pre-sized row offsets
inline void build_sparse_jacobian_v2(const SparseYBus& ybus,
                                     const InterleavedVarMap& vm,
                                     const std::vector<double>& V,
                                     const std::vector<double>& theta,
                                     const std::vector<double>& P_calc,
                                     const std::vector<double>& Q_calc,
                                     SparseCSR& J,
                                     int num_threads) {
    const int m = vm.m;
    if (ybus.n < 4096 || num_threads <= 1) {
        build_sparse_jacobian_interleaved(ybus, vm, V, theta, P_calc, Q_calc, J);
        return;
    }

    J.m = m;
    J.row_ptr.assign(m + 1, 0);
    // Exact row nnz count (deterministic, parallelizable)
    #pragma omp parallel for num_threads(num_threads) schedule(static)
    for (int row = 0; row < m; ++row) {
        const int i = vm.var_bus[row];
        int cnt = 0;
        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            if (vm.p_var[j] >= 0) cnt++;
            if (vm.q_var[j] >= 0) cnt++;
        }
        J.row_ptr[row + 1] = cnt;
    }
    for (int row = 0; row < m; ++row) {
        J.row_ptr[row + 1] += J.row_ptr[row];
    }
    const int total_nnz = J.row_ptr[m];
    J.col_idx.resize(total_nnz);
    J.val.resize(total_nnz);

    #pragma omp parallel for num_threads(num_threads) schedule(static)
    for (int row = 0; row < m; ++row) {
        const int i = vm.var_bus[row];
        const bool is_q = (vm.var_is_q[row] != 0);
        const double vi = V[i];
        const double ti = theta[i];
        int pos = J.row_ptr[row];

        for (int idx = ybus.row_ptr[i]; idx < ybus.row_ptr[i + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            const double gij = ybus.G[idx];
            const double bij = ybus.B[idx];
            const int pj = vm.p_var[j];
            const int qj = vm.q_var[j];

            if (!is_q) {
                if (i == j) {
                    J.col_idx[pos] = pj;
                    J.val[pos] = -Q_calc[i] - bij * vi * vi;
                    pos++;
                    if (qj >= 0) {
                        J.col_idx[pos] = qj;
                        J.val[pos] = P_calc[i] / vi + gij * vi;
                        pos++;
                    }
                } else {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = V[j];
                    if (pj >= 0) {
                        J.col_idx[pos] = pj;
                        J.val[pos] = vi * vj * (gij * s - bij * c);
                        pos++;
                    }
                    if (qj >= 0) {
                        J.col_idx[pos] = qj;
                        J.val[pos] = vi * (gij * c + bij * s);
                        pos++;
                    }
                }
            } else {
                if (i == j) {
                    if (pj >= 0) {
                        J.col_idx[pos] = pj;
                        J.val[pos] = P_calc[i] - gij * vi * vi;
                        pos++;
                    }
                    J.col_idx[pos] = qj;
                    J.val[pos] = Q_calc[i] / vi - bij * vi;
                    pos++;
                } else {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = V[j];
                    if (pj >= 0) {
                        J.col_idx[pos] = pj;
                        J.val[pos] = -vi * vj * (gij * c + bij * s);
                        pos++;
                    }
                    if (qj >= 0) {
                        J.col_idx[pos] = qj;
                        J.val[pos] = vi * (gij * s - bij * c);
                        pos++;
                    }
                }
            }
        }
    }
}

inline PowerFlowSolution solve_v2_rcm_sparse_pf(const Grid& grid,
                                                const NRConfig& cfg = NRConfig{},
                                                const PowerFlowSolution* init = nullptr,
                                                RCMStats* out_stats = nullptr,
                                                int num_threads = 4) {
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

    auto ybus = SparseYBus::build(grid);
    auto rcm = compute_rcm_ordering(ybus);
    auto vm = build_rcm_var_map(grid, rcm);
    const int m = vm.m;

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

    std::vector<double> P_calc(n), Q_calc(n), rhs(m), dx(m);
    SparseCSR J;
    RCMSparseLU lu;

    for (int iter = 0; iter < cfg.max_iter; ++iter) {
        eval_pq_sparse_v2(ybus, sol.V, sol.theta, P_calc, Q_calc, num_threads);

        for (int r = 0; r < m; ++r) {
            const int i = vm.var_bus[r];
            rhs[r] = vm.var_is_q[r] ? (Q_spec[i] - Q_calc[i]) : (P_spec[i] - P_calc[i]);
        }
        const double max_mis = avx2_max_abs(rhs);

        if (max_mis < cfg.tol_pu) {
            if (out_stats) {
                out_stats->bandwidth_before = rcm.bandwidth_before;
                out_stats->bandwidth_after = rcm.bandwidth_after;
                out_stats->lu_nnz = lu.last_lu_nnz;
                out_stats->jac_nnz = static_cast<int>(J.val.size());
            }
            sol.converged = true;
            sol.iterations = iter;
            return sol;
        }

        build_sparse_jacobian_v2(ybus, vm, sol.V, sol.theta, P_calc, Q_calc, J, num_threads);
        if (!lu.factorize_csr(J, 0.05) || !lu.solve(rhs, dx)) {
            sol.converged = false;
            sol.iterations = iter;
            return sol;
        }

        const double max_step = avx2_max_abs(dx);
        const double alpha = (max_step > 0.5) ? (0.5 / max_step) : 1.0;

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

} // namespace solvers
} // namespace northstar
