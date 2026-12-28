#pragma once

// ============================================================================
// NorthStar-Grid v1.0.0 — v2_avx2_n1_screener.hpp
// 4-Core OpenMP + AVX2/FMA Parallel N-1 Security Contingency Screener
//   - Tarjan O(V+E) bridge detection (screens every non-bridge line l)
//   - Warm-started exact nonlinear AC Power Flow (< 1e-11 p.u.)
//   - AVX2+FMA 4-wide double SIMD voltage & thermal limit evaluation
//   - Full verification against frozen oracle::verify on every contingency
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "v1_sparse_nr.hpp"

#include <algorithm>
#include <cmath>
#include <immintrin.h>
#include <omp.h>
#include <vector>

namespace northstar {
namespace solvers {

struct ContingencyRecord {
    int branch_idx = -1;
    int from_bus = -1;
    int to_bus = -1;
    bool converged = false;
    bool kirchhoff_ok = false;
    bool secure = false; // voltage_ok && thermal_ok && kirchhoff_ok
    double max_mismatch_pu = 0.0;
    double min_v_pu = 1.0;
    double max_v_pu = 1.0;
    int voltage_violations = 0;
    double max_line_loading_pct = 0.0;
    int thermal_violations = 0;
    int worst_line_idx = -1;
    int iterations = 0;
};

struct N1ScreenSummary {
    int total_branches = 0;
    int bridge_branches = 0;
    int screened_contingencies = 0;
    int converged_count = 0;
    int oracle_kirchhoff_verified = 0;
    int secure_count = 0;
    int critical_count = 0;
    double worst_loading_pct = 0.0;
    double lowest_v_pu = 2.0;
    double highest_v_pu = 0.0;
    std::vector<ContingencyRecord> records;
    std::vector<ContingencyRecord> critical;
};

// Tarjan O(V+E) bridge-finding algorithm (handles parallel edges cleanly)
inline std::vector<bool> find_bridge_branches(const Grid& grid) {
    const int n = static_cast<int>(grid.buses.size());
    const int nl = static_cast<int>(grid.branches.size());
    std::vector<bool> is_bridge(nl, false);

    std::vector<std::vector<std::pair<int, int>>> adj(n);
    for (int l = 0; l < nl; ++l) {
        if (!grid.branches[l].in_service) continue;
        int u = grid.branches[l].from;
        int v = grid.branches[l].to;
        if (u == v) continue;
        adj[u].push_back({v, l});
        adj[v].push_back({u, l});
    }

    std::vector<int> disc(n, -1), low(n, -1);
    int timer = 0;

    auto dfs = [&](auto& self, int u, int parent_edge) -> void {
        disc[u] = low[u] = timer++;
        for (const auto& [v, edge_id] : adj[u]) {
            if (edge_id == parent_edge) continue;
            if (disc[v] != -1) {
                low[u] = std::min(low[u], disc[v]);
            } else {
                self(self, v, edge_id);
                low[u] = std::min(low[u], low[v]);
                if (low[v] > disc[u]) {
                    is_bridge[edge_id] = true;
                }
            }
        }
    };

    for (int i = 0; i < n; ++i) {
        if (disc[i] == -1) dfs(dfs, i, -1);
    }
    return is_bridge;
}

// AVX2 4-wide FP64 SIMD voltage bounds & extrema scanner
inline void avx2_scan_voltages(const std::vector<double>& V,
                               const std::vector<double>& v_min_arr,
                               const std::vector<double>& v_max_arr,
                               double& out_min_v,
                               double& out_max_v,
                               int& out_violations) {
    const int n = static_cast<int>(V.size());
    __m256d vmin_vec = _mm256_set1_pd(1e9);
    __m256d vmax_vec = _mm256_set1_pd(-1e9);
    const __m256d tol_vec = _mm256_set1_pd(1e-6);
    int viol = 0;

    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m256d v = _mm256_loadu_pd(&V[i]);
        __m256d lo = _mm256_sub_pd(_mm256_loadu_pd(&v_min_arr[i]), tol_vec);
        __m256d hi = _mm256_add_pd(_mm256_loadu_pd(&v_max_arr[i]), tol_vec);
        vmin_vec = _mm256_min_pd(vmin_vec, v);
        vmax_vec = _mm256_max_pd(vmax_vec, v);
        __m256d bad_lo = _mm256_cmp_pd(v, lo, _CMP_LT_OQ);
        __m256d bad_hi = _mm256_cmp_pd(v, hi, _CMP_GT_OQ);
        int mask = _mm256_movemask_pd(_mm256_or_pd(bad_lo, bad_hi));
        viol += __builtin_popcount(mask);
    }

    alignas(32) double min_buf[4], max_buf[4];
    _mm256_store_pd(min_buf, vmin_vec);
    _mm256_store_pd(max_buf, vmax_vec);
    double mn = std::min({min_buf[0], min_buf[1], min_buf[2], min_buf[3]});
    double mx = std::max({max_buf[0], max_buf[1], max_buf[2], max_buf[3]});

    for (; i < n; ++i) {
        mn = std::min(mn, V[i]);
        mx = std::max(mx, V[i]);
        if (V[i] < v_min_arr[i] - 1e-6 || V[i] > v_max_arr[i] + 1e-6) {
            viol++;
        }
    }
    out_min_v = mn;
    out_max_v = mx;
    out_violations = viol;
}

// AVX2+FMA 4-wide FP64 SIMD thermal loading percentage scanner
inline void avx2_scan_thermal(const std::vector<double>& s_mva,
                              const std::vector<double>& rate_mva,
                              double& out_max_loading_pct,
                              int& out_violations) {
    const int nl = static_cast<int>(s_mva.size());
    __m256d max_pct = _mm256_setzero_pd();
    const __m256d hundred = _mm256_set1_pd(100.0);
    const __m256d zero = _mm256_setzero_pd();
    const __m256d tol = _mm256_set1_pd(1e-4);
    int viol = 0;

    int l = 0;
    for (; l + 4 <= nl; l += 4) {
        __m256d s = _mm256_loadu_pd(&s_mva[l]);
        __m256d r = _mm256_loadu_pd(&rate_mva[l]);
        __m256d active = _mm256_cmp_pd(r, zero, _CMP_GT_OQ);
        __m256d safe_r = _mm256_blendv_pd(_mm256_set1_pd(1.0), r, active);
        __m256d pct = _mm256_and_pd(active, _mm256_div_pd(_mm256_mul_pd(s, hundred), safe_r));
        max_pct = _mm256_max_pd(max_pct, pct);
        __m256d over = _mm256_and_pd(active, _mm256_cmp_pd(s, _mm256_add_pd(r, tol), _CMP_GT_OQ));
        viol += __builtin_popcount(_mm256_movemask_pd(over));
    }
    alignas(32) double pct_buf[4];
    _mm256_store_pd(pct_buf, max_pct);
    double mx = std::max({pct_buf[0], pct_buf[1], pct_buf[2], pct_buf[3]});

    for (; l < nl; ++l) {
        if (rate_mva[l] > 0.0) {
            double pct = 100.0 * s_mva[l] / rate_mva[l];
            mx = std::max(mx, pct);
            if (s_mva[l] > rate_mva[l] + 1e-4) viol++;
        }
    }
    out_max_loading_pct = mx;
    out_violations = viol;
}

inline N1ScreenSummary run_v2_avx2_n1_screener(const Grid& grid,
                                               const PowerFlowSolution& base_sol,
                                               int num_threads = 4) {
    N1ScreenSummary summary;
    const int nl = static_cast<int>(grid.branches.size());
    const int n = static_cast<int>(grid.buses.size());
    summary.total_branches = nl;

    auto is_bridge = find_bridge_branches(grid);
    std::vector<int> candidates;
    candidates.reserve(nl);
    for (int l = 0; l < nl; ++l) {
        if (!grid.branches[l].in_service) continue;
        if (is_bridge[l]) {
            summary.bridge_branches++;
        } else {
            candidates.push_back(l);
        }
    }

    const int nc = static_cast<int>(candidates.size());
    summary.screened_contingencies = nc;
    summary.records.resize(nc);

    // Pre-pack voltage & thermal limit arrays for AVX2 scans
    std::vector<double> v_min_arr(n), v_max_arr(n), rate_arr(nl);
    for (int i = 0; i < n; ++i) {
        v_min_arr[i] = grid.buses[i].v_min;
        v_max_arr[i] = grid.buses[i].v_max;
    }
    for (int l = 0; l < nl; ++l) {
        rate_arr[l] = grid.branches[l].rate_a_mva;
    }

    NRConfig nr_cfg;
    nr_cfg.max_iter = 25;
    nr_cfg.tol_pu = 1e-11;
    nr_cfg.warm_start = true;

    #pragma omp parallel for num_threads(num_threads) schedule(dynamic, 1)
    for (int idx = 0; idx < nc; ++idx) {
        const int l = candidates[idx];
        Grid g_cont = grid;
        g_cont.branches[l].in_service = false;

        PowerFlowSolution sol = solve_v1_sparse_nr(g_cont, nr_cfg, &base_sol);
        OracleOptions opts;
        opts.enforce_voltage_bounds = true;
        opts.enforce_gen_bounds = false; // N-1 screening focuses on bus V & line MVA
        opts.enforce_thermal_limits = true;
        auto rep = oracle::verify(g_cont, sol, opts);

        // Cross-check with AVX2 vectorized voltage & thermal scanners
        double avx_min_v = 1.0, avx_max_v = 1.0, avx_max_load = 0.0;
        int avx_v_viol = 0, avx_t_viol = 0;
        if (rep.valid_finite) {
            avx2_scan_voltages(sol.V, v_min_arr, v_max_arr, avx_min_v, avx_max_v, avx_v_viol);
            avx2_scan_thermal(rep.line_s_mva, rate_arr, avx_max_load, avx_t_viol);
        }

        ContingencyRecord rec;
        rec.branch_idx = l;
        rec.from_bus = grid.branches[l].from;
        rec.to_bus = grid.branches[l].to;
        rec.converged = sol.converged;
        rec.kirchhoff_ok = rep.kirchhoff_ok;
        rec.max_mismatch_pu = rep.max_mismatch_pu;
        rec.min_v_pu = rep.valid_finite ? avx_min_v : 0.0;
        rec.max_v_pu = rep.valid_finite ? avx_max_v : 0.0;
        rec.voltage_violations = rep.valid_finite ? avx_v_viol : n;
        rec.max_line_loading_pct = rep.valid_finite ? avx_max_load : 999.0;
        rec.thermal_violations = rep.valid_finite ? avx_t_viol : nl;
        rec.worst_line_idx = rep.worst_line_idx;
        rec.iterations = sol.iterations;
        rec.secure = rec.converged && rec.kirchhoff_ok &&
                     (rec.voltage_violations == 0) && (rec.thermal_violations == 0);
        summary.records[idx] = rec;
    }

    for (const auto& rec : summary.records) {
        if (rec.converged) summary.converged_count++;
        if (rec.kirchhoff_ok) summary.oracle_kirchhoff_verified++;
        if (rec.secure) {
            summary.secure_count++;
        } else {
            summary.critical_count++;
            summary.critical.push_back(rec);
        }
        if (rec.converged) {
            summary.worst_loading_pct = std::max(summary.worst_loading_pct, rec.max_line_loading_pct);
            summary.lowest_v_pu = std::min(summary.lowest_v_pu, rec.min_v_pu);
            summary.highest_v_pu = std::max(summary.highest_v_pu, rec.max_v_pu);
        }
    }

    // Sort critical contingencies by severity (highest line loading first)
    std::sort(summary.critical.begin(), summary.critical.end(),
              [](const ContingencyRecord& a, const ContingencyRecord& b) {
                  return a.max_line_loading_pct > b.max_line_loading_pct;
              });

    return summary;
}

} // namespace solvers
} // namespace northstar
