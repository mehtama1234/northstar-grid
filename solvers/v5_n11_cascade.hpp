#pragma once

// ============================================================================
// NorthStar-Grid v3.0.0 — solvers/v5_n11_cascade.hpp
// 4-Core OpenMP N-1-1 Double-Contingency Cascading Blackout Simulator
//   - Evaluates critical (line_i, line_j) double outages on IEEE-30 & IEEE-57
//   - Simulates progressive thermal overload tripping (S_ij > 1.15 * S_max)
//   - Executes emergency corrective redispatch & targeted load shedding
//     until steady-state survival (S_ij <= S_max on all active lines)
//   - Verifies 100% of surviving states against frozen v1 ac_powerflow_oracle
//     AND frozen v3 grid_v3_oracle::verify_n11_cascade
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v3_oracle.hpp"
#include "v1_sparse_nr.hpp"
#include "v2_avx2_n1_screener.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <omp.h>
#include <string>
#include <utility>
#include <vector>

namespace northstar {
namespace solvers {

struct N11CascadeConfig {
    double trip_threshold = 1.15;    // Trip line when S_ij > 1.15 * S_max
    int max_cascade_stages = 8;      // Max progressive tripping stages
    int max_corrective_iters = 16;   // Max emergency redispatch / load-shed steps
    int top_k_lines = 16;            // Top-K heavily loaded non-bridge lines => K*(K-1)/2 pairs
    int num_threads = 4;             // OpenMP threads
};

struct N11PairResult {
    int line_i = -1;
    int line_j = -1;
    int cascade_stages = 0;
    bool survived = false;
    bool oracle_verified = false;
    int lines_tripped = 0;
    double load_shed_mw = 0.0;
    double load_shed_pct = 0.0;
    double final_max_loading_pct = 0.0;
    double final_mismatch_pu = 0.0;
    CascadeOutageState state;
    CascadeOracleReport oracle_report;
};

struct N11CascadeSummary {
    std::string grid_name;
    int buses = 0;
    int branches = 0;
    int pairs_evaluated = 0;
    int survived_count = 0;
    int blackout_count = 0;
    int zero_cascade_count = 0;
    int cascades_triggered = 0;
    int max_cascade_depth = 0;
    int total_lines_tripped = 0;
    int oracle_verified_count = 0;
    double avg_load_shed_pct = 0.0;
    double worst_load_shed_pct = 0.0;
    double worst_mismatch_pu = 0.0;
    double runtime_4t_ms = 0.0;
    std::vector<N11PairResult> worst_events;
};

namespace detail_n11 {

// Check whether all buses remain connected to slack_bus under current in_service branches
inline bool is_grid_connected(const Grid& g, int skip_branch = -1) {
    const int n = static_cast<int>(g.buses.size());
    const int nl = static_cast<int>(g.branches.size());
    if (n <= 1) return true;

    std::vector<std::vector<int>> adj(n);
    for (int l = 0; l < nl; ++l) {
        if (l == skip_branch || !g.branches[l].in_service) continue;
        int u = g.branches[l].from;
        int v = g.branches[l].to;
        if (u >= 0 && u < n && v >= 0 && v < n && u != v) {
            adj[u].push_back(v);
            adj[v].push_back(u);
        }
    }

    std::vector<uint8_t> vis(n, 0);
    std::vector<int> q;
    q.reserve(n);
    vis[0] = 1;
    q.push_back(0);
    size_t head = 0;
    while (head < q.size()) {
        int u = q[head++];
        for (int v : adj[u]) {
            if (!vis[v]) {
                vis[v] = 1;
                q.push_back(v);
            }
        }
    }
    return static_cast<int>(q.size()) == n;
}

// Re-balance non-slack generator outputs proportionally after load shedding
inline void rebalance_generators_for_load(Grid& work,
                                          const Grid& base_grid,
                                          const std::vector<double>& load_shed_mw,
                                          int slack_gen) {
    const int n = static_cast<int>(work.buses.size());
    const int ng = static_cast<int>(work.gens.size());
    double base_load = 0.0;
    double cur_load = 0.0;
    for (int i = 0; i < n; ++i) {
        base_load += std::max(0.0, base_grid.buses[i].pd_mw);
        cur_load += std::max(0.0, base_grid.buses[i].pd_mw - load_shed_mw[i]);
    }
    const double ratio = (base_load > 1e-6) ? std::clamp(cur_load / base_load, 0.1, 1.0) : 1.0;

    for (int g = 0; g < ng; ++g) {
        if (!work.gens[g].in_service || g == slack_gen) continue;
        double target = base_grid.gens[g].pg_mw * ratio;
        work.gens[g].pg_mw = std::clamp(target, work.gens[g].p_min, work.gens[g].p_max);
    }
}

// Apply load_shed_mw cleanly to work grid buses (proportional Q shedding)
inline void apply_load_shed(Grid& work, const Grid& base_grid, const std::vector<double>& load_shed_mw) {
    const int n = static_cast<int>(work.buses.size());
    for (int i = 0; i < n; ++i) {
        const double pd0 = base_grid.buses[i].pd_mw;
        if (pd0 > 1e-9) {
            const double shed = std::clamp(load_shed_mw[i], 0.0, pd0);
            const double keep = std::max(0.0, (pd0 - shed) / pd0);
            work.buses[i].pd_mw = pd0 * keep;
            work.buses[i].qd_mvar = base_grid.buses[i].qd_mvar * keep;
        }
    }
}

// Simulate a single (line_i, line_j) double outage with progressive tripping + corrective control
inline N11PairResult simulate_n11_pair(const Grid& base_grid,
                                       const PowerFlowSolution& base_sol,
                                       int line_i,
                                       int line_j,
                                       int slack_gen,
                                       const N11CascadeConfig& cfg) {
    N11PairResult out;
    out.line_i = line_i;
    out.line_j = line_j;

    const int n = static_cast<int>(base_grid.buses.size());
    const int nl = static_cast<int>(base_grid.branches.size());
    const int ng = static_cast<int>(base_grid.gens.size());

    out.state.initial_branch_1 = line_i;
    out.state.initial_branch_2 = line_j;
    out.state.load_shed_mw.assign(n, 0.0);

    Grid work = base_grid;
    work.branches[line_i].in_service = false;
    work.branches[line_j].in_service = false;

    NRConfig nr_cfg;
    nr_cfg.max_iter = 30;
    nr_cfg.tol_pu = 1e-11;
    nr_cfg.warm_start = true;

    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = 1e-8;
    pf_opts.enforce_voltage_bounds = false;
    pf_opts.enforce_gen_bounds = true;
    pf_opts.enforce_thermal_limits = true;

    PowerFlowSolution cur_sol = base_sol;
    OracleReport cur_rep;

    auto solve_with_recovery = [&]() -> bool {
        cur_sol = solve_v1_sparse_nr(work, nr_cfg, &cur_sol);
        if (!cur_sol.converged) {
            NRConfig flat_cfg = nr_cfg;
            flat_cfg.warm_start = false;
            cur_sol = solve_v1_sparse_nr(work, flat_cfg, nullptr);
        }
        // If voltage collapse occurs, shed 15% remaining load per step until PF converges
        for (int attempt = 0; !cur_sol.converged && attempt < 6; ++attempt) {
            for (int b = 0; b < n; ++b) {
                double rem = std::max(0.0, base_grid.buses[b].pd_mw - out.state.load_shed_mw[b]);
                out.state.load_shed_mw[b] += 0.15 * rem;
            }
            apply_load_shed(work, base_grid, out.state.load_shed_mw);
            rebalance_generators_for_load(work, base_grid, out.state.load_shed_mw, slack_gen);
            NRConfig flat_cfg = nr_cfg;
            flat_cfg.warm_start = false;
            cur_sol = solve_v1_sparse_nr(work, flat_cfg, nullptr);
        }
        if (!cur_sol.converged) return false;
        cur_rep = oracle::verify(work, cur_sol, pf_opts);
        return cur_rep.valid_finite && cur_rep.kirchhoff_ok;
    };

    // Phase 1: Progressive thermal overload cascade (trip lines with S_ij > 1.15 * S_max)
    for (int stage = 0; stage < cfg.max_cascade_stages; ++stage) {
        if (!solve_with_recovery()) {
            out.survived = false;
            return out;
        }

        // Collect all active lines exceeding trip_threshold * rate_a_mva
        std::vector<std::pair<double, int>> overloads;
        for (int l = 0; l < nl; ++l) {
            if (!work.branches[l].in_service || work.branches[l].rate_a_mva <= 0.0) continue;
            double ratio = cur_rep.line_s_mva[l] / work.branches[l].rate_a_mva;
            if (ratio > cfg.trip_threshold) {
                overloads.push_back({ratio, l});
            }
        }
        if (overloads.empty()) {
            break;
        }

        // Sort worst-overloaded first; trip non-bridge overloaded lines (at most 2 per stage)
        std::sort(overloads.begin(), overloads.end(),
                  [](const auto& a, const auto& b) { return a.first > b.first; });
        int tripped_this_stage = 0;
        for (const auto& [ratio, l] : overloads) {
            (void)ratio;
            if (is_grid_connected(work, l)) {
                work.branches[l].in_service = false;
                out.state.tripped_branches.push_back(l);
                tripped_this_stage++;
                if (tripped_this_stage >= 2) break;
            }
        }
        if (tripped_this_stage > 0) {
            out.cascade_stages++;
        } else {
            // Remaining overloaded lines are bridges — break to emergency corrective control
            break;
        }
    }

    // Phase 2: Emergency corrective redispatch & targeted load shedding until S_ij <= S_max
    bool ok = false;
    for (int it = 0; it < cfg.max_corrective_iters; ++it) {
        if (!solve_with_recovery()) {
            out.survived = false;
            return out;
        }
        if (cur_rep.all_ok) {
            ok = true;
            break;
        }

        // 2a. Fix slack generator bound violations via non-slack redispatch
        if (slack_gen >= 0 && cur_rep.gen_p_violations > 0) {
            double p_slack = cur_rep.resolved_Pg_mw[slack_gen];
            double delta = 0.0;
            if (p_slack > work.gens[slack_gen].p_max - 1.0) {
                delta = p_slack - (work.gens[slack_gen].p_max - 2.0); // need others to increase
            } else if (p_slack < work.gens[slack_gen].p_min + 1.0) {
                delta = p_slack - (work.gens[slack_gen].p_min + 2.0); // need others to decrease
            }
            if (std::abs(delta) > 1e-3) {
                double avail = 0.0;
                for (int g = 0; g < ng; ++g) {
                    if (!work.gens[g].in_service || g == slack_gen) continue;
                    avail += (delta > 0.0) ? std::max(0.0, work.gens[g].p_max - work.gens[g].pg_mw)
                                           : std::max(0.0, work.gens[g].pg_mw - work.gens[g].p_min);
                }
                if (avail > 1e-6) {
                    double frac = std::min(1.0, std::abs(delta) / avail);
                    for (int g = 0; g < ng; ++g) {
                        if (!work.gens[g].in_service || g == slack_gen) continue;
                        if (delta > 0.0) {
                            work.gens[g].pg_mw += frac * std::max(0.0, work.gens[g].p_max - work.gens[g].pg_mw);
                        } else {
                            work.gens[g].pg_mw -= frac * std::max(0.0, work.gens[g].pg_mw - work.gens[g].p_min);
                        }
                    }
                }
            }
        }

        // 2b. Relieve thermal overloads (S_ij > S_max) via targeted receiving-end load shedding
        if (cur_rep.thermal_violations > 0) {
            double worst_ratio = 1.0;
            std::vector<double> bus_shed_add(n, 0.0);
            for (int l = 0; l < nl; ++l) {
                if (!work.branches[l].in_service || work.branches[l].rate_a_mva <= 0.0) continue;
                double ratio = cur_rep.line_s_mva[l] / work.branches[l].rate_a_mva;
                if (ratio > 0.995) {
                    worst_ratio = std::max(worst_ratio, ratio);
                    int f = work.branches[l].from;
                    int t = work.branches[l].to;
                    int recv = (cur_sol.theta[f] >= cur_sol.theta[t]) ? t : f;
                    double excess_mw = std::max(1.0, (ratio - 0.97) * work.branches[l].rate_a_mva);
                    bus_shed_add[recv] += excess_mw;
                }
            }

            // Apply targeted shedding at receiving buses, plus mild system-wide relief if receiving buses have little load
            double targeted_applied = 0.0;
            for (int b = 0; b < n; ++b) {
                if (bus_shed_add[b] > 0.0) {
                    double rem = std::max(0.0, base_grid.buses[b].pd_mw - out.state.load_shed_mw[b]);
                    double add = std::min(rem, bus_shed_add[b]);
                    out.state.load_shed_mw[b] += add;
                    targeted_applied += add;
                }
            }
            if (targeted_applied < 2.0 || it >= 4) {
                double frac = std::clamp(0.65 * (worst_ratio - 0.97), 0.03, 0.25);
                for (int b = 0; b < n; ++b) {
                    double rem = std::max(0.0, base_grid.buses[b].pd_mw - out.state.load_shed_mw[b]);
                    out.state.load_shed_mw[b] += frac * rem;
                }
            }
            apply_load_shed(work, base_grid, out.state.load_shed_mw);
            rebalance_generators_for_load(work, base_grid, out.state.load_shed_mw, slack_gen);
        }
    }

    if (!ok) {
        out.survived = false;
        return out;
    }

    // Populate final state and verify independently with frozen v3 + v1 oracles
    out.state.survived = true;
    out.state.final_sol = cur_sol;
    out.state.redispatch_pg_mw.resize(ng);
    for (int g = 0; g < ng; ++g) {
        out.state.redispatch_pg_mw[g] = work.gens[g].pg_mw;
    }

    CascadeOracleOptions c_opts;
    c_opts.mismatch_tol_pu = 1e-8;
    c_opts.enforce_thermal_limits = true;
    c_opts.enforce_gen_bounds = true;
    c_opts.enforce_voltage_bounds = false;

    out.oracle_report = oracle_v3::verify_n11_cascade(base_grid, out.state, c_opts);
    out.survived = true;
    out.oracle_verified = out.oracle_report.all_ok;
    out.lines_tripped = out.oracle_report.cascade_tripped_count;
    out.load_shed_mw = out.oracle_report.total_load_shed_mw;
    out.load_shed_pct = out.oracle_report.load_shed_pct;
    out.final_max_loading_pct = out.oracle_report.max_line_loading_pct;
    out.final_mismatch_pu = out.oracle_report.max_mismatch_pu;
    return out;
}

} // namespace detail_n11

// Run 4-Core OpenMP N-1-1 Double-Contingency Cascading Blackout Simulation
inline N11CascadeSummary run_v5_n11_cascade(const Grid& grid,
                                            const N11CascadeConfig& cfg = N11CascadeConfig{}) {
    using Clock = std::chrono::steady_clock;
    auto t0 = Clock::now();

    N11CascadeSummary sum;
    sum.grid_name = grid.name;
    sum.buses = static_cast<int>(grid.buses.size());
    sum.branches = static_cast<int>(grid.branches.size());

    // Locate slack generator
    int slack_bus = 0;
    for (int i = 0; i < sum.buses; ++i) {
        if (grid.buses[i].type == BusType::SLACK) {
            slack_bus = i;
            break;
        }
    }
    int slack_gen = -1;
    for (int g = 0; g < static_cast<int>(grid.gens.size()); ++g) {
        if (grid.gens[g].in_service && grid.gens[g].bus == slack_bus) {
            slack_gen = g;
            break;
        }
    }

    // Solve base case and rank non-bridge branches by base loading %
    PowerFlowSolution base_sol = solve_v1_sparse_nr(grid);
    OracleReport base_rep = oracle::verify(grid, base_sol);
    std::vector<bool> bridges = find_bridge_branches(grid);

    std::vector<std::pair<double, int>> ranked_lines;
    for (int l = 0; l < sum.branches; ++l) {
        if (!grid.branches[l].in_service || bridges[l]) continue;
        double load_pct = (grid.branches[l].rate_a_mva > 0.0)
                              ? (100.0 * base_rep.line_s_mva[l] / grid.branches[l].rate_a_mva)
                              : 0.0;
        ranked_lines.push_back({load_pct, l});
    }
    std::sort(ranked_lines.begin(), ranked_lines.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });

    const int K = std::min(cfg.top_k_lines, static_cast<int>(ranked_lines.size()));
    std::vector<std::pair<int, int>> pairs;
    for (int a = 0; a < K; ++a) {
        for (int b = a + 1; b < K; ++b) {
            int li = ranked_lines[a].second;
            int lj = ranked_lines[b].second;
            Grid tmp = grid;
            tmp.branches[li].in_service = false;
            tmp.branches[lj].in_service = false;
            if (detail_n11::is_grid_connected(tmp)) {
                pairs.push_back({li, lj});
            }
        }
    }

    const int np = static_cast<int>(pairs.size());
    sum.pairs_evaluated = np;
    std::vector<N11PairResult> results(np);

    #pragma omp parallel for num_threads(cfg.num_threads) schedule(dynamic, 2)
    for (int idx = 0; idx < np; ++idx) {
        results[idx] = detail_n11::simulate_n11_pair(
            grid, base_sol, pairs[idx].first, pairs[idx].second, slack_gen, cfg);
    }

    double sum_shed_pct = 0.0;
    for (const auto& r : results) {
        if (r.survived) {
            sum.survived_count++;
            if (r.oracle_verified) sum.oracle_verified_count++;
            if (r.lines_tripped == 0 && r.load_shed_mw < 1e-3) {
                sum.zero_cascade_count++;
            }
            if (r.lines_tripped > 0) {
                sum.cascades_triggered++;
                sum.total_lines_tripped += r.lines_tripped;
                sum.max_cascade_depth = std::max(sum.max_cascade_depth, r.cascade_stages);
            }
            sum_shed_pct += r.load_shed_pct;
            sum.worst_load_shed_pct = std::max(sum.worst_load_shed_pct, r.load_shed_pct);
            sum.worst_mismatch_pu = std::max(sum.worst_mismatch_pu, r.final_mismatch_pu);
        } else {
            sum.blackout_count++;
        }
    }
    sum.avg_load_shed_pct = (sum.survived_count > 0) ? (sum_shed_pct / sum.survived_count) : 0.0;

    // Sort descending by severity (lines_tripped, load_shed_pct) for top-5 worst events
    std::sort(results.begin(), results.end(), [](const N11PairResult& a, const N11PairResult& b) {
        if (a.lines_tripped != b.lines_tripped) return a.lines_tripped > b.lines_tripped;
        return a.load_shed_pct > b.load_shed_pct;
    });
    const int keep = std::min(5, np);
    sum.worst_events.assign(results.begin(), results.begin() + keep);

    auto t1 = Clock::now();
    sum.runtime_4t_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return sum;
}

} // namespace solvers
} // namespace northstar
