#pragma once

// ============================================================================
// NorthStar-Grid v2.0.0 — v3_sc_ac_opf.hpp
// Iterative N-1 Security-Constrained AC Optimal Power Flow (SC-AC-OPF)
//   - Starts from base N-0 AC-OPF solution (solvers/v3_ac_opf_microgrid.hpp)
//   - Screens all non-bridge N-1 contingencies via 4T AVX2/OpenMP screener
//   - Iteratively adds the most violated contingencies to the active security set
//   - Jointly optimizes generator active dispatch (Pg) and PV/Slack voltage
//     setpoints (Vg) via multi-scenario exact adjoint sensitivities (J_c^T lam_c)
//   - Verifies BOTH base case AND every credible N-1 contingency against the
//     frozen external physics oracle (0 thermal & 0 voltage violations!)
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "v1_sparse_nr.hpp"
#include "v2_avx2_n1_screener.hpp"
#include "v3_ac_opf_microgrid.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

namespace northstar {
namespace solvers {

struct SCACOPFResult {
    Grid optimized_grid;
    PowerFlowSolution base_solution;
    OracleReport base_oracle_report;
    N1ScreenSummary base_n1_summary; // N-1 screening of base N-0 AC-OPF
    N1ScreenSummary sc_n1_summary;   // N-1 screening of final SC-AC-OPF

    double base_opf_cost_per_hr = 0.0;
    double sc_opf_cost_per_hr = 0.0;
    double security_cost_delta_per_hr = 0.0;
    double security_cost_premium_pct = 0.0;

    int base_n1_critical_before = 0;
    int sc_n1_critical_after = 0;
    int post_contingency_thermal_violations = 0;
    int post_contingency_voltage_violations = 0;
    int active_contingencies_added = 0;
    int sc_outer_rounds = 0;
    bool all_n1_secure = false;
    bool base_oracle_ok = false;
    bool feasible = false;
};

namespace sc_detail {

// Evaluate penalty for a single scenario (base or contingency)
inline double eval_scenario_penalty(const Grid& g,
                                    const PowerFlowSolution& sol,
                                    const OracleReport& rep,
                                    double pen_w,
                                    bool is_base,
                                    double thermal_margin = 0.990,
                                    double v_margin = 0.0025) {
    double pen = 0.0;
    const int ng = static_cast<int>(g.gens.size());
    if (is_base) {
        for (int k = 0; k < ng; ++k) {
            if (!g.gens[k].in_service) continue;
            const double pg = rep.resolved_Pg_mw[k];
            const double p_hi = g.gens[k].p_max - 0.5;
            const double p_lo = g.gens[k].p_min + 0.5;
            if (pg > p_hi) {
                double d = pg - p_hi;
                pen += pen_w * d * d;
            } else if (pg < p_lo) {
                double d = p_lo - pg;
                pen += pen_w * d * d;
            }
            const double qg = rep.resolved_Qg_mvar[k];
            if (qg > g.gens[k].q_max - 0.5) {
                double d = qg - (g.gens[k].q_max - 0.5);
                pen += 0.25 * pen_w * d * d;
            } else if (qg < g.gens[k].q_min + 0.5) {
                double d = (g.gens[k].q_min + 0.5) - qg;
                pen += 0.25 * pen_w * d * d;
            }
        }
    }

    // Bus voltage bounds penalty
    const int n = static_cast<int>(g.buses.size());
    for (int i = 0; i < n; ++i) {
        const double v = sol.V[i];
        const double lo = g.buses[i].v_min + v_margin;
        const double hi = g.buses[i].v_max - v_margin;
        if (v < lo) {
            double d = lo - v;
            pen += pen_w * 20000.0 * d * d;
        } else if (v > hi) {
            double d = v - hi;
            pen += pen_w * 20000.0 * d * d;
        }
    }

    // Branch thermal MVA penalty
    const int nl = static_cast<int>(g.branches.size());
    for (int l = 0; l < nl; ++l) {
        if (!g.branches[l].in_service || g.branches[l].rate_a_mva <= 0.0) continue;
        const double lim = thermal_margin * g.branches[l].rate_a_mva;
        const double s = rep.line_s_mva[l];
        if (s > lim) {
            double d = s - lim;
            pen += pen_w * 3.0 * d * d;
        }
    }
    return pen;
}

// Accumulate exact adjoint gradients for one scenario (base or contingency)
inline bool accumulate_scenario_adjoint(const Grid& g,
                                        const SparseYBus& ybus,
                                        const InterleavedVarMap& vm,
                                        const PowerFlowSolution& sol,
                                        const OracleReport& rep,
                                        const SparseLUFactor& jac_lu,
                                        int slack_bus,
                                        int slack_gen,
                                        const std::vector<int>& ctrl_gens,
                                        const std::vector<int>& v_ctrl_gens,
                                        double pen_w,
                                        bool is_base,
                                        double thermal_margin,
                                        double v_margin,
                                        std::vector<double>& grad_pg,
                                        std::vector<double>& grad_vg) {
    const int n = static_cast<int>(g.buses.size());
    const int nl = static_cast<int>(g.branches.size());
    const int m = vm.m;
    const int nc = static_cast<int>(ctrl_gens.size());
    const int nv = static_cast<int>(v_ctrl_gens.size());

    std::vector<double> dL_dx(m, 0.0);
    std::vector<double> dL_dv_direct(n, 0.0);

    // 1. Base-case generation cost & slack bound penalty
    double dL_dPslack_mw = 0.0;
    if (is_base) {
        const double p_slack = rep.resolved_Pg_mw[slack_gen];
        dL_dPslack_mw = 2.0 * g.gens[slack_gen].c2 * p_slack + g.gens[slack_gen].c1;
        const double p_hi = g.gens[slack_gen].p_max - 0.5;
        const double p_lo = g.gens[slack_gen].p_min + 0.5;
        if (p_slack > p_hi) {
            dL_dPslack_mw += 2.0 * pen_w * (p_slack - p_hi);
        } else if (p_slack < p_lo) {
            dL_dPslack_mw -= 2.0 * pen_w * (p_lo - p_slack);
        }

        const double vs = sol.V[slack_bus];
        const double ts = sol.theta[slack_bus];
        for (int idx = ybus.row_ptr[slack_bus]; idx < ybus.row_ptr[slack_bus + 1]; ++idx) {
            const int j = ybus.col_idx[idx];
            const double gij = ybus.G[idx];
            const double bij = ybus.B[idx];
            if (j == slack_bus) {
                const double dPs_dvs = rep.P_calc_pu[slack_bus] / vs + gij * vs;
                dL_dv_direct[slack_bus] += dL_dPslack_mw * g.base_mva * dPs_dvs;
                continue;
            }
            const double dt = ts - sol.theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vj = sol.V[j];

            if (vm.p_var[j] >= 0) {
                const double dPs_dthj = vs * vj * (gij * s - bij * c);
                dL_dx[vm.p_var[j]] += dL_dPslack_mw * g.base_mva * dPs_dthj;
            }
            const double dPs_dvj = vs * (gij * c + bij * s);
            if (vm.q_var[j] >= 0) {
                dL_dx[vm.q_var[j]] += dL_dPslack_mw * g.base_mva * dPs_dvj;
            } else {
                dL_dv_direct[j] += dL_dPslack_mw * g.base_mva * dPs_dvj;
            }
        }
    }

    // 2. Thermal line limit penalty derivatives
    const double eps = 1e-6;
    for (int l = 0; l < nl; ++l) {
        const auto& br = g.branches[l];
        if (!br.in_service || br.rate_a_mva <= 0.0) continue;
        const double lim = thermal_margin * br.rate_a_mva;
        const double s0 = rep.line_s_mva[l];
        if (s0 <= lim) continue;
        const double dPhi_dS = 6.0 * pen_w * (s0 - lim);
        const int f = br.from;
        const int t = br.to;

        if (vm.p_var[f] >= 0) {
            double sp = detail::branch_flow_mva(br, g.base_mva, sol.V[f], sol.theta[f] + eps, sol.V[t], sol.theta[t]);
            dL_dx[vm.p_var[f]] += dPhi_dS * (sp - s0) / eps;
        }
        if (vm.p_var[t] >= 0) {
            double sp = detail::branch_flow_mva(br, g.base_mva, sol.V[f], sol.theta[f], sol.V[t], sol.theta[t] + eps);
            dL_dx[vm.p_var[t]] += dPhi_dS * (sp - s0) / eps;
        }
        {
            double sp = detail::branch_flow_mva(br, g.base_mva, sol.V[f] + eps, sol.theta[f], sol.V[t], sol.theta[t]);
            double ds = dPhi_dS * (sp - s0) / eps;
            if (vm.q_var[f] >= 0) dL_dx[vm.q_var[f]] += ds;
            else dL_dv_direct[f] += ds;
        }
        {
            double sp = detail::branch_flow_mva(br, g.base_mva, sol.V[f], sol.theta[f], sol.V[t] + eps, sol.theta[t]);
            double ds = dPhi_dS * (sp - s0) / eps;
            if (vm.q_var[t] >= 0) dL_dx[vm.q_var[t]] += ds;
            else dL_dv_direct[t] += ds;
        }
    }

    // 3. Voltage bound penalty derivatives on all buses
    for (int i = 0; i < n; ++i) {
        const double v = sol.V[i];
        const double lo = g.buses[i].v_min + v_margin;
        const double hi = g.buses[i].v_max - v_margin;
        double dv_pen = 0.0;
        if (v < lo) {
            dv_pen = -2.0 * pen_w * 20000.0 * (lo - v);
        } else if (v > hi) {
            dv_pen = 2.0 * pen_w * 20000.0 * (v - hi);
        }
        if (dv_pen != 0.0) {
            if (vm.q_var[i] >= 0) dL_dx[vm.q_var[i]] += dv_pen;
            else dL_dv_direct[i] += dv_pen;
        }
    }

    // Solve adjoint system J^T * lambda = dL_dx
    std::vector<double> lambda;
    if (!jac_lu.solve_transpose(dL_dx, lambda)) return false;

    // Accumulate dL / dPg_k
    for (int k = 0; k < nc; ++k) {
        const int gi = ctrl_gens[k];
        const int bus = g.gens[gi].bus;
        if (is_base) {
            const double pg = g.gens[gi].pg_mw;
            grad_pg[k] += 2.0 * g.gens[gi].c2 * pg + g.gens[gi].c1;
        }
        grad_pg[k] += lambda[vm.p_var[bus]] / g.base_mva;
    }

    // Accumulate dL / dVg_k = dL_dv_direct[b] - lambda^T * (dF / dV_b)
    for (int k = 0; k < nv; ++k) {
        const int gi = v_ctrl_gens[k];
        const int b = g.gens[gi].bus;
        double gv = dL_dv_direct[b];
        const double vb = sol.V[b];
        const double tb = sol.theta[b];

        // Iterate over all neighbors i of bus b via ybus row b (symmetric topology)
        for (int idx = ybus.row_ptr[b]; idx < ybus.row_ptr[b + 1]; ++idx) {
            const int i = ybus.col_idx[idx];
            if (i == b) {
                if (vm.p_var[b] >= 0) {
                    const double dPb_dvb = rep.P_calc_pu[b] / vb + ybus.G[idx] * vb;
                    gv -= lambda[vm.p_var[b]] * dPb_dvb;
                }
                continue;
            }
            // Find (i, b) entry in ybus row i (handles off-nominal taps accurately)
            double gib = 0.0, bib = 0.0;
            for (int ridx = ybus.row_ptr[i]; ridx < ybus.row_ptr[i + 1]; ++ridx) {
                if (ybus.col_idx[ridx] == b) {
                    gib = ybus.G[ridx];
                    bib = ybus.B[ridx];
                    break;
                }
            }
            const double dt = sol.theta[i] - tb;
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vi = sol.V[i];
            if (vm.p_var[i] >= 0) {
                const double dPi_dvb = vi * (gib * c + bib * s);
                gv -= lambda[vm.p_var[i]] * dPi_dvb;
            }
            if (vm.q_var[i] >= 0) {
                const double dQi_dvb = vi * (gib * s - bib * c);
                gv -= lambda[vm.q_var[i]] * dQi_dvb;
            }
        }
        grad_vg[k] += gv;
    }
    return true;
}

} // namespace sc_detail

inline SCACOPFResult solve_sc_ac_opf(const Grid& input_grid,
                                     int num_threads = 4,
                                     int max_sc_rounds = 6) {
    SCACOPFResult out;

    // 1. Solve baseline N-0 AC-OPF and run 4T N-1 screening to measure initial violations
    ACOPFResult base_opf = solve_ac_opf(input_grid, -1, 45);
    out.base_opf_cost_per_hr = base_opf.opt_cost_per_hr;
    out.base_n1_summary = run_v2_avx2_n1_screener(base_opf.optimized_grid, base_opf.solution, num_threads);
    out.base_n1_critical_before = out.base_n1_summary.critical_count;

    // If base N-0 AC-OPF is already N-1 secure, we're done!
    if (out.base_n1_summary.critical_count == 0 && base_opf.oracle_report.all_ok) {
        out.optimized_grid = base_opf.optimized_grid;
        out.base_solution = base_opf.solution;
        out.base_oracle_report = base_opf.oracle_report;
        out.sc_n1_summary = out.base_n1_summary;
        out.sc_opf_cost_per_hr = base_opf.opt_cost_per_hr;
        out.security_cost_delta_per_hr = 0.0;
        out.security_cost_premium_pct = 0.0;
        out.sc_n1_critical_after = 0;
        out.post_contingency_thermal_violations = 0;
        out.post_contingency_voltage_violations = 0;
        out.active_contingencies_added = 0;
        out.sc_outer_rounds = 0;
        out.all_n1_secure = true;
        out.base_oracle_ok = true;
        out.feasible = true;
        return out;
    }

    // 2. Setup control variables: controllable non-slack Pg + all PV/Slack generator Vg
    Grid cur_grid = base_opf.optimized_grid;
    const int n = static_cast<int>(cur_grid.buses.size());
    const int ng = static_cast<int>(cur_grid.gens.size());

    int slack_bus = 0, slack_gen = 0;
    for (int i = 0; i < n; ++i) {
        if (cur_grid.buses[i].type == BusType::SLACK) { slack_bus = i; break; }
    }
    for (int g = 0; g < ng; ++g) {
        if (cur_grid.gens[g].bus == slack_bus && cur_grid.gens[g].in_service) {
            slack_gen = g;
            break;
        }
    }

    std::vector<int> ctrl_gens;
    std::vector<int> v_ctrl_gens;
    std::vector<bool> bus_has_vctrl(n, false);
    for (int g = 0; g < ng; ++g) {
        if (!cur_grid.gens[g].in_service) continue;
        int b = cur_grid.gens[g].bus;
        if (g != slack_gen && cur_grid.buses[b].type != BusType::SLACK) {
            ctrl_gens.push_back(g);
        }
        if (cur_grid.buses[b].type != BusType::PQ && !bus_has_vctrl[b]) {
            bus_has_vctrl[b] = true;
            v_ctrl_gens.push_back(g);
        }
    }
    const int nc = static_cast<int>(ctrl_gens.size());
    const int nv = static_cast<int>(v_ctrl_gens.size());

    const auto vm = InterleavedVarMap::build(cur_grid);
    const SparseYBus base_ybus = SparseYBus::build(cur_grid);

    NRConfig nr_cfg;
    nr_cfg.max_iter = 25;
    nr_cfg.tol_pu = 1e-11;
    nr_cfg.warm_start = true;

    struct ActiveCont {
        int branch_idx;
        SparseYBus ybus;
        PowerFlowSolution sol;
        OracleReport rep;
        SparseLUFactor lu;
    };
    std::vector<ActiveCont> active_conts;
    std::set<int> active_set;

    auto sync_vg_to_buses = [](Grid& g) {
        for (const auto& gen : g.gens) {
            if (gen.in_service && g.buses[gen.bus].type != BusType::PQ) {
                g.buses[gen.bus].v_init = gen.vg_pu;
            }
        }
    };

    SparseLUFactor base_lu;
    PowerFlowSolution base_sol = solve_v1_sparse_nr_with_ybus(cur_grid, base_ybus, nr_cfg, &base_opf.solution, &base_lu);
    OracleReport base_rep = oracle::verify(cur_grid, base_sol);
    N1ScreenSummary last_screen = out.base_n1_summary;

    const double thermal_margin = 0.990;
    const double v_margin = 0.0025;

    // 3. Iterative Security-Constrained Cutting-Plane Loop
    for (int round = 0; round < max_sc_rounds; ++round) {
        out.sc_outer_rounds = round + 1;

        // Add up to 4 most violated critical contingencies not already in active_set
        int newly_added = 0;
        for (const auto& rec : last_screen.critical) {
            if (active_set.count(rec.branch_idx) == 0) {
                active_set.insert(rec.branch_idx);
                Grid gc = cur_grid;
                gc.branches[rec.branch_idx].in_service = false;
                ActiveCont ac;
                ac.branch_idx = rec.branch_idx;
                ac.ybus = SparseYBus::build(gc);
                ac.sol = solve_v1_sparse_nr_with_ybus(gc, ac.ybus, nr_cfg, &base_sol, &ac.lu);
                ac.rep = oracle::verify(gc, ac.sol);
                active_conts.push_back(std::move(ac));
                newly_added++;
                if (newly_added >= 4) break;
            }
        }
        out.active_contingencies_added = static_cast<int>(active_conts.size());

        // Inner coupled multi-scenario adjoint optimization
        double pen_w = 400.0 * std::pow(2.5, static_cast<double>(round));
        auto eval_total_obj = [&](const Grid& g,
                                  const PowerFlowSolution& bsol,
                                  const OracleReport& brep,
                                  const std::vector<ActiveCont>& acs,
                                  double pw) -> double {
            double obj = brep.total_cost_per_hr +
                         sc_detail::eval_scenario_penalty(g, bsol, brep, pw, true, thermal_margin, v_margin);
            for (const auto& ac : acs) {
                Grid gc = g;
                gc.branches[ac.branch_idx].in_service = false;
                obj += sc_detail::eval_scenario_penalty(gc, ac.sol, ac.rep, pw, false, thermal_margin, v_margin);
            }
            return obj;
        };

        double cur_obj = eval_total_obj(cur_grid, base_sol, base_rep, active_conts, pen_w);

        for (int it = 0; it < 55; ++it) {
            std::vector<double> grad_pg(nc, 0.0);
            std::vector<double> grad_vg(nv, 0.0);

            if (!sc_detail::accumulate_scenario_adjoint(
                    cur_grid, base_ybus, vm, base_sol, base_rep, base_lu,
                    slack_bus, slack_gen, ctrl_gens, v_ctrl_gens,
                    pen_w, true, thermal_margin, v_margin, grad_pg, grad_vg)) {
                break;
            }

            bool adj_ok = true;
            for (const auto& ac : active_conts) {
                if (!ac.sol.converged) { adj_ok = false; break; }
                Grid gc = cur_grid;
                gc.branches[ac.branch_idx].in_service = false;
                if (!sc_detail::accumulate_scenario_adjoint(
                        gc, ac.ybus, vm, ac.sol, ac.rep, ac.lu,
                        slack_bus, slack_gen, ctrl_gens, v_ctrl_gens,
                        pen_w, false, thermal_margin, v_margin, grad_pg, grad_vg)) {
                    adj_ok = false;
                    break;
                }
            }
            if (!adj_ok) break;

            // Scale step sizes separately for Pg (MW) and Vg (p.u.)
            double max_gp = 0.0, max_gv = 0.0;
            for (double x : grad_pg) max_gp = std::max(max_gp, std::abs(x));
            for (double x : grad_vg) max_gv = std::max(max_gv, std::abs(x));
            if (max_gp < 1e-4 && max_gv < 1e-4) break;

            // Normalized initial step: at most 18 MW on Pg, 0.012 p.u. on Vg
            double step_p = (max_gp > 1e-9) ? std::min(18.0 / max_gp, 0.25) : 0.0;
            double step_v = (max_gv > 1e-9) ? std::min(0.012 / max_gv, 1e-5) : 0.0;

            bool accepted = false;
            double scale = 1.0;
            for (int ls = 0; ls < 12; ++ls) {
                Grid trial_g = cur_grid;
                for (int k = 0; k < nc; ++k) {
                    int gi = ctrl_gens[k];
                    double p_new = cur_grid.gens[gi].pg_mw - scale * step_p * grad_pg[k];
                    trial_g.gens[gi].pg_mw = std::clamp(p_new, trial_g.gens[gi].p_min, trial_g.gens[gi].p_max);
                }
                for (int k = 0; k < nv; ++k) {
                    int gi = v_ctrl_gens[k];
                    int b = trial_g.gens[gi].bus;
                    double v_new = cur_grid.gens[gi].vg_pu - scale * step_v * grad_vg[k];
                    double vlo = trial_g.buses[b].v_min + 0.001;
                    double vhi = trial_g.buses[b].v_max - 0.001;
                    trial_g.gens[gi].vg_pu = std::clamp(v_new, vlo, vhi);
                }
                sync_vg_to_buses(trial_g);

                SparseLUFactor t_base_lu;
                PowerFlowSolution t_base_sol = solve_v1_sparse_nr_with_ybus(trial_g, base_ybus, nr_cfg, &base_sol, &t_base_lu);
                if (!t_base_sol.converged) { scale *= 0.5; continue; }
                OracleReport t_base_rep = oracle::verify(trial_g, t_base_sol);

                std::vector<ActiveCont> t_acs = active_conts;
                bool all_conv = true;
                for (auto& ac : t_acs) {
                    Grid gc = trial_g;
                    gc.branches[ac.branch_idx].in_service = false;
                    ac.sol = solve_v1_sparse_nr_with_ybus(gc, ac.ybus, nr_cfg, &ac.sol, &ac.lu);
                    if (!ac.sol.converged) { all_conv = false; break; }
                    ac.rep = oracle::verify(gc, ac.sol);
                }
                if (!all_conv) { scale *= 0.5; continue; }

                double t_obj = eval_total_obj(trial_g, t_base_sol, t_base_rep, t_acs, pen_w);
                if (t_obj < cur_obj - 1e-6) {
                    cur_grid = std::move(trial_g);
                    base_sol = std::move(t_base_sol);
                    base_rep = std::move(t_base_rep);
                    base_lu = std::move(t_base_lu);
                    active_conts = std::move(t_acs);
                    cur_obj = t_obj;
                    accepted = true;
                    break;
                }
                scale *= 0.5;
            }

            // Check if all active contingencies and base case are strictly feasible
            bool active_secure = base_rep.all_ok;
            for (const auto& ac : active_conts) {
                if (!ac.rep.kirchhoff_ok || ac.rep.thermal_violations > 0 || ac.rep.voltage_violations > 0) {
                    active_secure = false;
                    break;
                }
            }
            if (!accepted) {
                if (!active_secure && pen_w < 1e6) {
                    pen_w *= 5.0;
                    cur_obj = eval_total_obj(cur_grid, base_sol, base_rep, active_conts, pen_w);
                } else {
                    break;
                }
            }
        }

        // Full 4T N-1 security re-screening against frozen oracle
        last_screen = run_v2_avx2_n1_screener(cur_grid, base_sol, num_threads);
        if (last_screen.critical_count == 0 && base_rep.all_ok) {
            break;
        }
    }

    // Populate final verified outputs
    base_sol.Pg_mw = base_rep.resolved_Pg_mw;
    base_sol.Qg_mvar = base_rep.resolved_Qg_mvar;

    out.optimized_grid = cur_grid;
    out.base_solution = base_sol;
    out.base_oracle_report = base_rep;
    out.sc_n1_summary = last_screen;
    out.sc_opf_cost_per_hr = base_rep.total_cost_per_hr;
    out.security_cost_delta_per_hr = out.sc_opf_cost_per_hr - out.base_opf_cost_per_hr;
    out.security_cost_premium_pct = (out.base_opf_cost_per_hr > 0.0)
                                        ? 100.0 * out.security_cost_delta_per_hr / out.base_opf_cost_per_hr
                                        : 0.0;
    out.sc_n1_critical_after = last_screen.critical_count;

    int total_t_viol = 0, total_v_viol = 0;
    for (const auto& rec : last_screen.records) {
        total_t_viol += rec.thermal_violations;
        total_v_viol += rec.voltage_violations;
    }
    out.post_contingency_thermal_violations = total_t_viol;
    out.post_contingency_voltage_violations = total_v_viol;
    out.base_oracle_ok = base_rep.all_ok;
    out.all_n1_secure = (last_screen.critical_count == 0 &&
                         last_screen.oracle_kirchhoff_verified == last_screen.screened_contingencies &&
                         total_t_viol == 0 && total_v_viol == 0);
    out.feasible = out.base_oracle_ok && out.all_n1_secure;
    return out;
}

} // namespace solvers
} // namespace northstar
