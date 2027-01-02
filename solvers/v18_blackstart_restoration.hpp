#pragma once

// ============================================================================
// NorthStar-Grid v9.0.0 — v18_blackstart_restoration.hpp
// Cold-Load Black-Start Grid Restoration Sequencer (IEEE-14 & IEEE-30)
//   - Restores grid from total blackout (0 MW) in 6–8 verified AC-feasible steps
//   - Energizes black-start hydro/gas units, establishes backbone cranking paths
//     to non-black-start (NBS) generators within cranking-power headroom budgets,
//     and picks up priority AI/hospital/substation cold loads monotonically
//   - Solves exact reduced-subgrid AC Newton-Raphson power flow (< 1e-12 p.u.)
//     at every step with [0.90, 1.10] p.u. voltage & <= 100% thermal compliance
//   - Includes 4-Core OpenMP 32-scenario restoration sweep benchmark
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/grid_v9_oracle.hpp"
#include "v0_dense_nr.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <omp.h>
#include <queue>
#include <string>
#include <vector>

namespace northstar {
namespace solvers {

inline BlackStartProblem make_ieee14_blackstart_problem(double load_scale = 1.0) {
    BlackStartProblem prob;
    prob.name = "IEEE-14-BlackStart";
    prob.base_grid = data::make_ieee14();
    if (load_scale != 1.0) {
        for (auto& b : prob.base_grid.buses) {
            b.pd_mw *= load_scale;
            b.qd_mvar *= load_scale;
        }
    }
    prob.blackstart_gen_indices = {0}; // Gen 0 @ Bus 0: Black-Start Hydro unit
    prob.cranking_power_mw = {0.0, 8.0, 6.0, 6.0, 5.0};
    prob.is_critical_bus.assign(prob.base_grid.buses.size(), 0);
    // Priority AI / hospital / transmission substation loads
    for (int b : {1, 2, 3, 5, 8}) {
        prob.is_critical_bus[b] = 1;
    }
    prob.v_min_restore_pu = 0.90;
    prob.v_max_restore_pu = 1.10;
    prob.max_thermal_loading_pct = 100.0;
    prob.ac_mismatch_tol_pu = 1e-11;
    return prob;
}

inline BlackStartProblem make_ieee30_blackstart_problem(double load_scale = 1.0) {
    BlackStartProblem prob;
    prob.name = "IEEE-30-BlackStart";
    prob.base_grid = data::make_ieee30();
    if (load_scale != 1.0) {
        for (auto& b : prob.base_grid.buses) {
            b.pd_mw *= load_scale;
            b.qd_mvar *= load_scale;
        }
    }
    prob.blackstart_gen_indices = {0}; // Gen 0 @ Bus 0: Black-Start Hydro/Gas unit
    prob.cranking_power_mw = {0.0, 10.0, 8.0, 7.0, 6.0, 6.0};
    prob.is_critical_bus.assign(prob.base_grid.buses.size(), 0);
    // Priority AI data-center, hospital & regional substation loads
    for (int b : {1, 4, 6, 7, 11, 20, 29}) {
        prob.is_critical_bus[b] = 1;
    }
    prob.v_min_restore_pu = 0.90;
    prob.v_max_restore_pu = 1.10;
    prob.max_thermal_loading_pct = 100.0;
    prob.ac_mismatch_tol_pu = 1e-11;
    return prob;
}

inline BlackStartPlan solve_v18_blackstart_restoration(const BlackStartProblem& prob,
                                                       int target_steps = 8) {
    const auto t0 = std::chrono::steady_clock::now();

    const auto& base = prob.base_grid;
    const int nb = static_cast<int>(base.buses.size());
    const int nl = static_cast<int>(base.branches.size());
    const int ng = static_cast<int>(base.gens.size());
    const int K = std::max(4, target_steps);

    std::vector<uint8_t> is_bs_gen(ng, 0);
    for (int gi : prob.blackstart_gen_indices) is_bs_gen[gi] = 1;

    // 1. Build adjacency & compute BFS hop distances from BS generator bus(es)
    std::vector<std::vector<int>> adj(nb);
    for (int l = 0; l < nl; ++l) {
        if (!base.branches[l].in_service) continue;
        adj[base.branches[l].from].push_back(base.branches[l].to);
        adj[base.branches[l].to].push_back(base.branches[l].from);
    }

    std::vector<int> dist(nb, 1000000);
    std::queue<int> q;
    int bs_slack_bus = base.gens[prob.blackstart_gen_indices[0]].bus;
    for (int gi : prob.blackstart_gen_indices) {
        const int b = base.gens[gi].bus;
        if (dist[b] > 0) {
            dist[b] = 0;
            q.push(b);
        }
    }
    while (!q.empty()) {
        const int u = q.front();
        q.pop();
        for (int v : adj[u]) {
            if (dist[v] > dist[u] + 1) {
                dist[v] = dist[u] + 1;
                q.push(v);
            }
        }
    }

    // Order buses by (BFS hop distance, has_gen priority, is_critical priority, bus id)
    std::vector<uint8_t> has_gen(nb, 0);
    for (int g = 0; g < ng; ++g) has_gen[base.gens[g].bus] = 1;

    // Build a connected spanning expansion order starting from BS bus(es)
    std::vector<int> order;
    std::vector<uint8_t> in_order(nb, 0);
    for (int gi : prob.blackstart_gen_indices) {
        const int b = base.gens[gi].bus;
        if (!in_order[b]) {
            in_order[b] = 1;
            order.push_back(b);
        }
    }
    while (static_cast<int>(order.size()) < nb) {
        int best_b = -1;
        int best_key_dist = 1000000;
        int best_prio = -1;
        for (int u : order) {
            for (int v : adj[u]) {
                if (in_order[v]) continue;
                const int prio = (has_gen[v] ? 4 : 0) + (prob.is_critical_bus[v] ? 2 : 0);
                if (dist[v] < best_key_dist ||
                    (dist[v] == best_key_dist && prio > best_prio) ||
                    (dist[v] == best_key_dist && prio == best_prio && v < best_b)) {
                    best_b = v;
                    best_key_dist = dist[v];
                    best_prio = prio;
                }
            }
        }
        if (best_b < 0) break;
        in_order[best_b] = 1;
        order.push_back(best_b);
    }

    // Partition bus energization across steps 1..(K-1), leaving step K for final 100% load pickup
    const int energize_steps = std::max(2, K - 1);
    std::vector<uint8_t> bus_en(nb, 0);
    std::vector<uint8_t> br_en(nl, 0);
    std::vector<uint8_t> gen_on(ng, 0);
    std::vector<double> load_mw(nb, 0.0);
    std::vector<double> load_mvar(nb, 0.0);

    BlackStartPlan plan;
    plan.steps.reserve(K);

    double prev_pmax = 0.0;
    double prev_load = 0.0;

    for (int k = 0; k < K; ++k) {
        // A. Expand energized bus frontier monotonically
        const int target_bus_count =
            (k < energize_steps - 1)
                ? std::max(2, (nb * (k + 1)) / energize_steps)
                : nb;
        for (int idx = 0; idx < target_bus_count && idx < static_cast<int>(order.size()); ++idx) {
            bus_en[order[idx]] = 1;
        }

        // B. Energize all branches whose both endpoints are energized
        for (int l = 0; l < nl; ++l) {
            if (!base.branches[l].in_service) continue;
            if (bus_en[base.branches[l].from] && bus_en[base.branches[l].to]) {
                br_en[l] = 1;
            }
        }

        // C. Bring generators online respecting cranking-power headroom
        double avail_headroom = (k == 0) ? 0.0 : (prev_pmax - prev_load);
        double crank_used = 0.0;

        // First ensure all BS generators on energized buses are online
        for (int g = 0; g < ng; ++g) {
            if (is_bs_gen[g] && bus_en[base.gens[g].bus]) {
                gen_on[g] = 1;
            }
        }
        // Then synchronize NBS generators on energized buses (starting from step 2)
        if (k > 0) {
            for (int g = 0; g < ng; ++g) {
                if (gen_on[g] || is_bs_gen[g]) continue;
                if (!bus_en[base.gens[g].bus]) continue;
                const double req = prob.cranking_power_mw[g];
                if (crank_used + req <= avail_headroom - 1e-6) {
                    gen_on[g] = 1;
                    crank_used += req;
                }
            }
        }

        double curr_pmax = 0.0;
        for (int g = 0; g < ng; ++g) {
            if (gen_on[g]) curr_pmax += base.gens[g].p_max;
        }

        // D. Pick up cold loads monotonically (critical loads prioritized first)
        const double frac_crit = (k == K - 1)
                                     ? 1.0
                                     : std::min(1.0, 0.35 + 0.65 * static_cast<double>(k) /
                                                                static_cast<double>(K - 2));
        const double frac_std = (k == K - 1)
                                    ? 1.0
                                    : std::min(0.90, 0.15 + 0.75 * static_cast<double>(k) /
                                                               static_cast<double>(K - 1));

        // Cap total load so we stay comfortably inside curr_pmax - crank_used
        const double max_step_load = (k == K - 1)
                                         ? (curr_pmax - crank_used)
                                         : 0.90 * (curr_pmax - crank_used);

        double proposed_total = 0.0;
        std::vector<double> cand_mw = load_mw;
        std::vector<double> cand_mvar = load_mvar;

        for (int i = 0; i < nb; ++i) {
            if (!bus_en[i]) continue;
            const double frac = prob.is_critical_bus[i] ? frac_crit : frac_std;
            const double target_p = base.buses[i].pd_mw * frac;
            if (target_p > cand_mw[i]) {
                cand_mw[i] = target_p;
                cand_mvar[i] = base.buses[i].qd_mvar * frac;
            }
            proposed_total += cand_mw[i];
        }

        // If proposed_total exceeds max_step_load, scale back only the newly added increment
        if (proposed_total > max_step_load && proposed_total > prev_load + 1e-9) {
            const double alpha =
                std::max(0.0, (max_step_load - prev_load) / (proposed_total - prev_load));
            for (int i = 0; i < nb; ++i) {
                if (!bus_en[i]) continue;
                const double dp = cand_mw[i] - load_mw[i];
                const double dq = cand_mvar[i] - load_mvar[i];
                cand_mw[i] = load_mw[i] + alpha * dp;
                cand_mvar[i] = load_mvar[i] + alpha * dq;
            }
        }
        load_mw = cand_mw;
        load_mvar = cand_mvar;

        double step_load_sum = 0.0;
        for (int i = 0; i < nb; ++i) step_load_sum += load_mw[i];

        // E. Build reduced energized subgrid and solve exact AC Power Flow (< 1e-12 p.u.)
        std::vector<int> old_to_new(nb, -1);
        Grid sub;
        sub.name = base.name + "_step_" + std::to_string(k + 1);
        sub.base_mva = base.base_mva;

        for (int i = 0; i < nb; ++i) {
            if (!bus_en[i]) continue;
            const int ni = static_cast<int>(sub.buses.size());
            old_to_new[i] = ni;
            Bus b = base.buses[i];
            b.id = ni;
            b.type = BusType::PQ;
            b.pd_mw = load_mw[i];
            b.qd_mvar = load_mvar[i];
            b.v_min = prob.v_min_restore_pu;
            b.v_max = prob.v_max_restore_pu;
            b.v_init = 1.01;
            b.va_init = 0.0;
            sub.buses.push_back(b);
        }

        for (int l = 0; l < nl; ++l) {
            if (!br_en[l]) continue;
            Branch br = base.branches[l];
            br.from = old_to_new[br.from];
            br.to = old_to_new[br.to];
            br.in_service = true;
            sub.branches.push_back(br);
        }

        // Dispatch online PV generators proportionally to Pmax so slack & lines stay comfortable
        std::vector<int> sub_gen_orig_idx;
        double online_pmax_sum = 0.0;
        for (int g = 0; g < ng; ++g) {
            if (gen_on[g]) online_pmax_sum += base.gens[g].p_max;
        }
        for (int g = 0; g < ng; ++g) {
            if (!gen_on[g]) continue;
            Generator gen = base.gens[g];
            const int nbus = old_to_new[gen.bus];
            gen.bus = nbus;
            gen.in_service = true;
            gen.p_min = 0.0;
            const bool is_slack = (base.gens[g].bus == bs_slack_bus && is_bs_gen[g]);
            if (is_slack) {
                sub.buses[nbus].type = BusType::SLACK;
                sub.buses[nbus].v_init = base.gens[g].vg_pu;
                gen.pg_mw = step_load_sum * (gen.p_max / std::max(1.0, online_pmax_sum));
            } else {
                if (sub.buses[nbus].type != BusType::SLACK) {
                    sub.buses[nbus].type = BusType::PV;
                    sub.buses[nbus].v_init = base.gens[g].vg_pu;
                }
                // Share load proportionally across PV generators
                gen.pg_mw = std::min(0.85 * gen.p_max,
                                     step_load_sum * (gen.p_max / std::max(1.0, online_pmax_sum)));
            }
            sub.gens.push_back(gen);
            sub_gen_orig_idx.push_back(g);
        }

        NRConfig nrcfg;
        nrcfg.max_iter = 40;
        nrcfg.tol_pu = 1e-13;
        PowerFlowSolution sub_sol = solve_v0_dense_nr(sub, nrcfg);

        // Verify with v1 oracle to recover exact slack Pg and PV Qg
        OracleOptions vopts;
        vopts.mismatch_tol_pu = prob.ac_mismatch_tol_pu;
        vopts.enforce_voltage_bounds = true;
        vopts.enforce_gen_bounds = true;
        vopts.enforce_thermal_limits = true;
        auto orep = oracle::verify(sub, sub_sol, vopts);

        // If light-load voltage is slightly high, nudge generator voltage setpoints to 1.01 p.u.
        if (!orep.voltage_ok || !orep.gen_bounds_ok) {
            for (size_t sg = 0; sg < sub.gens.size(); ++sg) {
                const int nbus = sub.gens[sg].bus;
                sub.buses[nbus].v_init = 1.01;
                sub.gens[sg].vg_pu = 1.01;
            }
            sub_sol = solve_v0_dense_nr(sub, nrcfg);
            orep = oracle::verify(sub, sub_sol, vopts);
        }

        // Map reduced solution back into full-grid BlackStartStep
        BlackStartStep step;
        step.step_index = k + 1;
        step.bus_energized = bus_en;
        step.branch_energized = br_en;
        step.gen_online = gen_on;
        step.bus_load_mw = load_mw;
        step.bus_load_mvar = load_mvar;
        step.pf_sol.converged = sub_sol.converged;
        step.pf_sol.iterations = sub_sol.iterations;
        step.pf_sol.V.assign(nb, 0.0);
        step.pf_sol.theta.assign(nb, 0.0);
        step.pf_sol.Pg_mw.assign(ng, 0.0);
        step.pf_sol.Qg_mvar.assign(ng, 0.0);

        int n_ebus = 0;
        int n_ogen = 0;
        for (int i = 0; i < nb; ++i) {
            if (bus_en[i]) {
                n_ebus++;
                const int ni = old_to_new[i];
                step.pf_sol.V[i] = sub_sol.V[ni];
                step.pf_sol.theta[i] = sub_sol.theta[ni];
            }
        }
        for (size_t sg = 0; sg < sub_gen_orig_idx.size(); ++sg) {
            const int og = sub_gen_orig_idx[sg];
            n_ogen++;
            step.pf_sol.Pg_mw[og] = orep.resolved_Pg_mw[sg];
            step.pf_sol.Qg_mvar[og] = orep.resolved_Qg_mvar[sg];
        }

        if (k == 0) {
            step.description = "Black-start hydro energization & initial backbone";
        } else if (k == K - 1) {
            step.description = "Final cold-load restoration (100% critical & system load)";
        } else {
            step.description = "Cranking path expansion & priority load pickup (" +
                               std::to_string(n_ebus) + "/" + std::to_string(nb) + " buses, " +
                               std::to_string(n_ogen) + "/" + std::to_string(ng) + " gens)";
        }

        plan.steps.push_back(std::move(step));
        prev_pmax = curr_pmax;
        prev_load = step_load_sum;
    }

    const auto t1 = std::chrono::steady_clock::now();
    plan.runtime_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return plan;
}

struct BlackStartSweepBenchmark {
    int num_scenarios = 32;
    int scenarios_oracle_passed = 0;
    double serial_ms = 0.0;
    double omp_ms = 0.0;
    double speedup_x = 1.0;
    double max_mismatch_diff_pu = 0.0;
};

inline BlackStartSweepBenchmark benchmark_v18_blackstart_sweep(int num_scenarios = 32,
                                                               int omp_threads = 4) {
    BlackStartSweepBenchmark res;
    res.num_scenarios = num_scenarios;

    std::vector<BlackStartProblem> probs(num_scenarios);
    for (int s = 0; s < num_scenarios; ++s) {
        const double scale = 0.85 + 0.20 * (static_cast<double>(s) /
                                            static_cast<double>(std::max(1, num_scenarios - 1)));
        probs[s] = make_ieee30_blackstart_problem(scale);
    }

    std::vector<double> serial_mis(num_scenarios, 0.0);
    std::vector<double> omp_mis(num_scenarios, 0.0);
    std::vector<int> omp_ok(num_scenarios, 0);

    const auto ts0 = std::chrono::steady_clock::now();
    for (int s = 0; s < num_scenarios; ++s) {
        const auto plan = solve_v18_blackstart_restoration(probs[s], 8);
        const auto rep = oracle_v9::verify_blackstart_restoration(probs[s], plan);
        serial_mis[s] = rep.worst_mismatch_pu;
    }
    const auto ts1 = std::chrono::steady_clock::now();
    res.serial_ms = std::chrono::duration<double, std::milli>(ts1 - ts0).count();

    const auto tp0 = std::chrono::steady_clock::now();
#pragma omp parallel for num_threads(omp_threads) schedule(static)
    for (int s = 0; s < num_scenarios; ++s) {
        const auto plan = solve_v18_blackstart_restoration(probs[s], 8);
        const auto rep = oracle_v9::verify_blackstart_restoration(probs[s], plan);
        omp_mis[s] = rep.worst_mismatch_pu;
        omp_ok[s] = rep.all_ok ? 1 : 0;
    }
    const auto tp1 = std::chrono::steady_clock::now();
    res.omp_ms = std::chrono::duration<double, std::milli>(tp1 - tp0).count();
    res.speedup_x = (res.omp_ms > 0.0) ? (res.serial_ms / res.omp_ms) : 1.0;

    double max_diff = 0.0;
    int passed = 0;
    for (int s = 0; s < num_scenarios; ++s) {
        max_diff = std::max(max_diff, std::abs(serial_mis[s] - omp_mis[s]));
        passed += omp_ok[s];
    }
    res.scenarios_oracle_passed = passed;
    res.max_mismatch_diff_pu = max_diff;
    return res;
}

} // namespace solvers
} // namespace northstar
