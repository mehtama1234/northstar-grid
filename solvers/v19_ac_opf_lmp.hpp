#pragma once

// ============================================================================
// NorthStar-Grid v10.0.0 — v19_ac_opf_lmp.hpp
// Exact AC-OPF Locational Marginal Pricing (LMP) Decomposition &
// FTR Revenue Adequacy Solver (SQP / Active-Set Newton + 4-Core OpenMP Sweep)
// Verified against Frozen v10 External Physics Oracle (oracle/grid_v10_oracle.hpp).
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/grid_v10_oracle.hpp"
#include "v1_sparse_nr.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <omp.h>
#include <string>
#include <vector>

namespace northstar {
namespace solvers {

// ----------------------------------------------------------------------------
// Congested IEEE-14 & IEEE-30 LMP Problem Factories
// ----------------------------------------------------------------------------
inline LmpOpfProblem make_ieee14_congested_lmp_problem() {
    LmpOpfProblem prob;
    prob.name = "IEEE-14-Congested-LMP";
    prob.grid = data::make_ieee14();
    // Tighten corridor (1->2) and (0->1) so economic dispatch hits real thermal congestion
    // while remaining strictly AC-feasible with interior voltage & reactive bounds.
    prob.grid.branches[0].rate_a_mva = 72.0; // Bus 0 -> Bus 1
    prob.grid.branches[2].rate_a_mva = 48.0; // Bus 1 -> Bus 2
    prob.require_congestion = true;
    return prob;
}

inline LmpOpfProblem make_ieee30_congested_lmp_problem() {
    LmpOpfProblem prob;
    prob.name = "IEEE-30-Congested-LMP";
    prob.grid = data::make_ieee30();
    // Tighten key export corridors on IEEE-30 to create realistic
    // LMP nodal price separation and positive FTR merchandising surplus.
    prob.grid.branches[4].rate_a_mva = 32.0;  // Bus 1 -> Bus 4
    prob.grid.branches[15].rate_a_mva = 45.0; // Bus 11 -> Bus 12 (gen export corridor)
    prob.require_congestion = true;
    return prob;
}

namespace detail_v19 {

// Dense LU factorization (in-place) with partial pivoting for fast multi-RHS solves
struct DenseLU {
    int n = 0;
    std::vector<double> lu;
    std::vector<int> piv;
    bool valid = false;

    bool factor(int dim, const std::vector<double>& A) {
        n = dim;
        lu = A;
        piv.resize(n);
        for (int i = 0; i < n; ++i) piv[i] = i;
        valid = false;
        if (n <= 0) {
            valid = true;
            return true;
        }
        for (int col = 0; col < n; ++col) {
            int p = col;
            double max_v = std::abs(lu[static_cast<size_t>(col) * n + col]);
            for (int r = col + 1; r < n; ++r) {
                const double v = std::abs(lu[static_cast<size_t>(r) * n + col]);
                if (v > max_v) {
                    max_v = v;
                    p = r;
                }
            }
            if (!std::isfinite(max_v) || max_v < 1e-15) return false;
            if (p != col) {
                std::swap(piv[col], piv[p]);
                for (int c = 0; c < n; ++c) {
                    std::swap(lu[static_cast<size_t>(col) * n + c],
                              lu[static_cast<size_t>(p) * n + c]);
                }
            }
            const double diag = lu[static_cast<size_t>(col) * n + col];
            for (int r = col + 1; r < n; ++r) {
                const double f = lu[static_cast<size_t>(r) * n + col] / diag;
                lu[static_cast<size_t>(r) * n + col] = f;
                if (f == 0.0) continue;
                for (int c = col + 1; c < n; ++c) {
                    lu[static_cast<size_t>(r) * n + c] -= f * lu[static_cast<size_t>(col) * n + c];
                }
            }
        }
        valid = true;
        return true;
    }

    bool solve(const std::vector<double>& b, std::vector<double>& x) const {
        if (!valid) return false;
        x.assign(n, 0.0);
        for (int i = 0; i < n; ++i) x[i] = b[piv[i]];
        for (int i = 0; i < n; ++i) {
            double s = x[i];
            for (int j = 0; j < i; ++j) {
                s -= lu[static_cast<size_t>(i) * n + j] * x[j];
            }
            x[i] = s;
        }
        for (int i = n - 1; i >= 0; --i) {
            double s = x[i];
            for (int j = i + 1; j < n; ++j) {
                s -= lu[static_cast<size_t>(i) * n + j] * x[j];
            }
            const double diag = lu[static_cast<size_t>(i) * n + i];
            if (std::abs(diag) < 1e-15) return false;
            x[i] = s / diag;
        }
        return true;
    }
};

// Small-scale exact Active-Set Convex QP Solver:
//   min  0.5 * d^T H d + g^T d
//   s.t. C_k^T d <= rhs_k   for k = 0..nc-1
// Returns primal step d (size m) and dual multipliers lambda >= 0 (size nc).
struct LinearConstraint {
    std::vector<double> a; // size m
    double rhs = 0.0;      // a^T d <= rhs
    int tag_kind = 0;      // 0 = gen bound, 1 = line from, 2 = line to
    int tag_idx = -1;
};

inline bool solve_small_convex_qp(int m,
                                  const std::vector<double>& H,
                                  const std::vector<double>& g,
                                  const std::vector<LinearConstraint>& cons,
                                  std::vector<double>& d_out,
                                  std::vector<double>& lam_out) {
    const int nc = static_cast<int>(cons.size());
    d_out.assign(m, 0.0);
    lam_out.assign(nc, 0.0);

    // Solve KKT equality system for a given working set W:
    //   [ H    A_W^T ] [ d ] = [ -g   ]
    //   [ A_W    0   ] [ u ]   [ rhsW ]
    auto solve_eq = [&](const std::vector<int>& W,
                        std::vector<double>& d,
                        std::vector<double>& u) -> bool {
        const int nw = static_cast<int>(W.size());
        const int sz = m + nw;
        std::vector<double> K(static_cast<size_t>(sz) * sz, 0.0);
        std::vector<double> rhs(sz, 0.0);
        for (int i = 0; i < m; ++i) {
            rhs[i] = -g[i];
            for (int j = 0; j < m; ++j) {
                K[static_cast<size_t>(i) * sz + j] = H[static_cast<size_t>(i) * m + j];
            }
        }
        for (int r = 0; r < nw; ++r) {
            const auto& c = cons[W[r]];
            rhs[m + r] = c.rhs;
            for (int j = 0; j < m; ++j) {
                K[static_cast<size_t>(m + r) * sz + j] = c.a[j];
                K[static_cast<size_t>(j) * sz + (m + r)] = c.a[j];
            }
        }
        std::vector<double> sol;
        if (!oracle_v10::solve_dense_real(sz, K, rhs, sol)) return false;
        d.assign(sol.begin(), sol.begin() + m);
        u.assign(sol.begin() + m, sol.end());
        return true;
    };

    // Dual-feasible / Primal active-set loop (Goldfarb-Idnani style via working set)
    std::vector<int> W;
    std::vector<uint8_t> in_W(nc, 0);

    // Start from unconstrained minimizer
    std::vector<double> d, u;
    if (!solve_eq(W, d, u)) return false;

    for (int iter = 0; iter < 60; ++iter) {
        // Check primal feasibility: find most violated constraint not in W
        int worst_k = -1;
        double worst_viol = 1e-11;
        for (int k = 0; k < nc; ++k) {
            if (in_W[k]) continue;
            double lhs = 0.0;
            for (int j = 0; j < m; ++j) lhs += cons[k].a[j] * d[j];
            const double viol = lhs - cons[k].rhs;
            if (viol > worst_viol) {
                worst_viol = viol;
                worst_k = k;
            }
        }

        if (worst_k >= 0) {
            // Try adding worst_k to W; if linearly dependent, drop a negative-dual or least-useful constraint
            W.push_back(worst_k);
            in_W[worst_k] = 1;
            std::vector<double> d_new, u_new;
            if (!solve_eq(W, d_new, u_new)) {
                // Linearly dependent: try replacing a constraint with smallest/negative multiplier
                W.pop_back();
                in_W[worst_k] = 0;
                int drop_pos = -1;
                double min_u = std::numeric_limits<double>::infinity();
                for (int r = 0; r < static_cast<int>(W.size()); ++r) {
                    if (u[r] < min_u) {
                        min_u = u[r];
                        drop_pos = r;
                    }
                }
                if (drop_pos < 0) break;
                in_W[W[drop_pos]] = 0;
                W[drop_pos] = worst_k;
                in_W[worst_k] = 1;
                if (!solve_eq(W, d_new, u_new)) break;
            }
            d = std::move(d_new);
            u = std::move(u_new);
            continue;
        }

        // Primal feasible! Check dual feasibility (all u_r >= -1e-11)
        int drop_pos = -1;
        double most_neg = -1e-11;
        for (int r = 0; r < static_cast<int>(W.size()); ++r) {
            if (u[r] < most_neg) {
                most_neg = u[r];
                drop_pos = r;
            }
        }
        if (drop_pos < 0) {
            // Optimal!
            d_out = d;
            lam_out.assign(nc, 0.0);
            for (int r = 0; r < static_cast<int>(W.size()); ++r) {
                lam_out[W[r]] = std::max(0.0, u[r]);
            }
            return true;
        }
        // Drop most negative multiplier from W and re-solve
        in_W[W[drop_pos]] = 0;
        W.erase(W.begin() + drop_pos);
        if (!solve_eq(W, d, u)) return false;
    }

    // Fallback: return best iterate found
    d_out = d;
    lam_out.assign(nc, 0.0);
    for (int r = 0; r < static_cast<int>(W.size()); ++r) {
        lam_out[W[r]] = std::max(0.0, u[r]);
    }
    return true;
}

} // namespace detail_v19

// ----------------------------------------------------------------------------
// v19 Exact AC-OPF + LMP Decomposition Solver
// ----------------------------------------------------------------------------
inline LmpOpfSolution solve_v19_ac_opf_lmp(const LmpOpfProblem& prob) {
    const auto t0 = std::chrono::steady_clock::now();
    LmpOpfSolution sol;
    const Grid& base = prob.grid;
    const int n = static_cast<int>(base.buses.size());
    const int nl = static_cast<int>(base.branches.size());
    const int ng = static_cast<int>(base.gens.size());

    sol.lmp_total.assign(n, 0.0);
    sol.lmp_congestion.assign(n, 0.0);
    sol.lmp_loss.assign(n, 0.0);
    sol.mu_line_from.assign(nl, 0.0);
    sol.mu_line_to.assign(nl, 0.0);

    // Identify slack bus and active non-slack generators
    int slack_bus = -1;
    std::vector<int> theta_idx(n, -1);
    std::vector<int> v_idx(n, -1);
    int n_ns = 0, n_pq = 0;
    for (int i = 0; i < n; ++i) {
        if (base.buses[i].type == BusType::SLACK && slack_bus < 0) {
            slack_bus = i;
        } else {
            theta_idx[i] = n_ns++;
        }
        if (base.buses[i].type == BusType::PQ) {
            v_idx[i] = n_pq++;
        }
    }
    const int dim = n_ns + n_pq;

    int slack_gen = -1;
    std::vector<int> ctrl_gens;
    for (int g = 0; g < ng; ++g) {
        if (!base.gens[g].in_service) continue;
        if (base.gens[g].bus == slack_bus && slack_gen < 0) {
            slack_gen = g;
        } else {
            ctrl_gens.push_back(g);
        }
    }
    const int m = static_cast<int>(ctrl_gens.size());
    if (slack_bus < 0 || slack_gen < 0 || m <= 0) return sol;

    // Precompute Y_bus once
    std::vector<double> G, B;
    oracle::build_ybus_dense(base, G, B);
    const double Sbase = base.base_mva;

    Grid work = base;
    // Initialize non-slack gen dispatch at midpoint of bounds (or existing schedule)
    for (int g : ctrl_gens) {
        work.gens[g].pg_mw = std::clamp(work.gens[g].pg_mw,
                                        work.gens[g].p_min + 1.0,
                                        work.gens[g].p_max - 1.0);
    }

    PowerFlowSolution pf;
    std::vector<double> mu_f(nl, 0.0), mu_t(nl, 0.0);
    double nu_slack_max = 0.0, nu_slack_min = 0.0;
    std::vector<double> alpha_bus(n, 1.0);
    detail_v19::DenseLU j_t_lu;

    for (int sqp = 0; sqp < 40; ++sqp) {
        pf = solve_v1_sparse_nr(work, NRConfig{30, 1e-13, false});
        if (!pf.converged) break;

        // Compute P_calc, Q_calc at current PF point
        std::vector<double> P_calc(n, 0.0), Q_calc(n, 0.0);
        for (int i = 0; i < n; ++i) {
            const double vi = pf.V[i];
            const double ti = pf.theta[i];
            double pi = 0.0, qi = 0.0;
            for (int j = 0; j < n; ++j) {
                const double gij = G[static_cast<size_t>(i) * n + j];
                const double bij = B[static_cast<size_t>(i) * n + j];
                if (gij == 0.0 && bij == 0.0) continue;
                const double dt = ti - pf.theta[j];
                const double c = std::cos(dt);
                const double s = std::sin(dt);
                const double vivj = vi * pf.V[j];
                pi += vivj * (gij * c + bij * s);
                qi += vivj * (gij * s - bij * c);
            }
            P_calc[i] = pi;
            Q_calc[i] = qi;
        }

        // Resolve slack Pg
        double p_slack_mw = P_calc[slack_bus] * Sbase + work.buses[slack_bus].pd_mw;
        for (int g = 0; g < ng; ++g) {
            if (g != slack_gen && work.gens[g].in_service && work.gens[g].bus == slack_bus) {
                p_slack_mw -= work.gens[g].pg_mw;
            }
        }
        work.gens[slack_gen].pg_mw = p_slack_mw;

        // Build J_PF^T and grad_Pr
        std::vector<double> J_T(static_cast<size_t>(dim) * dim, 0.0);
        std::vector<double> grad_Pr(dim, 0.0);

        for (int i = 0; i < n; ++i) {
            const double vi = pf.V[i];
            const double ti = pf.theta[i];
            const double pi = P_calc[i];
            const double qi = Q_calc[i];
            const double gii = G[static_cast<size_t>(i) * n + i];
            const double bii = B[static_cast<size_t>(i) * n + i];

            for (int j = 0; j < n; ++j) {
                const double gij = G[static_cast<size_t>(i) * n + j];
                const double bij = B[static_cast<size_t>(i) * n + j];
                const double vj = pf.V[j];
                const double dt = ti - pf.theta[j];
                const double c = std::cos(dt);
                const double s = std::sin(dt);

                double dPi_dtj = 0.0, dPi_dvj = 0.0;
                if (i == j) {
                    dPi_dtj = (-qi - vi * vi * bii) * Sbase;
                    dPi_dvj = (pi / vi + vi * gii) * Sbase;
                } else {
                    dPi_dtj = vi * vj * (gij * s - bij * c) * Sbase;
                    dPi_dvj = vi * (gij * c + bij * s) * Sbase;
                }
                if (i == slack_bus) {
                    if (theta_idx[j] >= 0) grad_Pr[theta_idx[j]] = dPi_dtj;
                    if (v_idx[j] >= 0) grad_Pr[n_ns + v_idx[j]] = dPi_dvj;
                } else {
                    const int rp = theta_idx[i];
                    if (theta_idx[j] >= 0) J_T[static_cast<size_t>(theta_idx[j]) * dim + rp] = dPi_dtj;
                    if (v_idx[j] >= 0) J_T[static_cast<size_t>(n_ns + v_idx[j]) * dim + rp] = dPi_dvj;
                }

                if (v_idx[i] >= 0) {
                    double dQi_dtj = 0.0, dQi_dvj = 0.0;
                    if (i == j) {
                        dQi_dtj = (pi - vi * vi * gii) * Sbase;
                        dQi_dvj = (qi / vi - vi * bii) * Sbase;
                    } else {
                        dQi_dtj = -vi * vj * (gij * c + bij * s) * Sbase;
                        dQi_dvj = vi * (gij * s - bij * c) * Sbase;
                    }
                    const int rq = n_ns + v_idx[i];
                    if (theta_idx[j] >= 0) J_T[static_cast<size_t>(theta_idx[j]) * dim + rq] = dQi_dtj;
                    if (v_idx[j] >= 0) J_T[static_cast<size_t>(n_ns + v_idx[j]) * dim + rq] = dQi_dvj;
                }
            }
        }

        if (!j_t_lu.factor(dim, J_T)) break;

        // Solve J_PF^T * u_loss = -grad_Pr
        std::vector<double> rhs_loss(dim, 0.0), u_loss;
        for (int k = 0; k < dim; ++k) rhs_loss[k] = -grad_Pr[k];
        if (!j_t_lu.solve(rhs_loss, u_loss)) break;

        alpha_bus.assign(n, 1.0);
        for (int i = 0; i < n; ++i) {
            if (i != slack_bus) alpha_bus[i] = u_loss[theta_idx[i]];
        }

        // Build QP Hessian & Gradient in dP_ctrl (size m)
        const auto& g0 = work.gens[slack_gen];
        const double mc0 = 2.0 * g0.c2 * p_slack_mw + g0.c1;

        std::vector<double> H(static_cast<size_t>(m) * m, 0.0);
        std::vector<double> g_vec(m, 0.0);
        for (int a = 0; a < m; ++a) {
            const auto& ga = work.gens[ctrl_gens[a]];
            const double aa = alpha_bus[ga.bus];
            g_vec[a] = (2.0 * ga.c2 * ga.pg_mw + ga.c1) - mc0 * aa;
            for (int b = 0; b < m; ++b) {
                const double ab = alpha_bus[work.gens[ctrl_gens[b]].bus];
                H[static_cast<size_t>(a) * m + b] = 2.0 * g0.c2 * aa * ab;
            }
            H[static_cast<size_t>(a) * m + a] += 2.0 * ga.c2;
        }

        // Assemble linear constraints (gen P bounds + slack P bounds + thermal bounds)
        std::vector<detail_v19::LinearConstraint> cons;
        cons.reserve(2 * m + 2 + 2 * nl);

        for (int a = 0; a < m; ++a) {
            const auto& ga = work.gens[ctrl_gens[a]];
            // d_a <= p_max - pg
            detail_v19::LinearConstraint cu;
            cu.a.assign(m, 0.0);
            cu.a[a] = 1.0;
            cu.rhs = ga.p_max - ga.pg_mw;
            cons.push_back(std::move(cu));
            // -d_a <= pg - p_min
            detail_v19::LinearConstraint cl;
            cl.a.assign(m, 0.0);
            cl.a[a] = -1.0;
            cl.rhs = ga.pg_mw - ga.p_min;
            cons.push_back(std::move(cl));
        }

        // Slack bounds: P0 - sum(alpha_a * d_a) in [p_min0, p_max0]
        {
            detail_v19::LinearConstraint su;
            su.a.assign(m, 0.0);
            for (int a = 0; a < m; ++a) su.a[a] = -alpha_bus[work.gens[ctrl_gens[a]].bus];
            su.rhs = g0.p_max - p_slack_mw;
            su.tag_kind = 3;
            cons.push_back(std::move(su));

            detail_v19::LinearConstraint sl;
            sl.a.assign(m, 0.0);
            for (int a = 0; a < m; ++a) sl.a[a] = alpha_bus[work.gens[ctrl_gens[a]].bus];
            sl.rhs = p_slack_mw - g0.p_min;
            sl.tag_kind = 4;
            cons.push_back(std::move(sl));
        }

        // Thermal line flow constraints (from & to ends)
        double max_therm_viol = 0.0;
        for (int l = 0; l < nl; ++l) {
            const auto& br = work.branches[l];
            if (!br.in_service || br.rate_a_mva <= 0.0) continue;
            const auto bfs = oracle_v10::compute_branch_flow_and_sens(
                br, Sbase, pf.V[br.from], pf.V[br.to], pf.theta[br.from], pf.theta[br.to]);
            max_therm_viol = std::max(max_therm_viol, bfs.sf_mva - br.rate_a_mva);
            max_therm_viol = std::max(max_therm_viol, bfs.st_mva - br.rate_a_mva);

            const int f = br.from;
            const int t = br.to;

            if (bfs.sf_mva > 0.65 * br.rate_a_mva || mu_f[l] > 0.0) {
                std::vector<double> rhs_sf(dim, 0.0), u_sf;
                if (theta_idx[f] >= 0) rhs_sf[theta_idx[f]] = -bfs.dsf_dtf;
                if (theta_idx[t] >= 0) rhs_sf[theta_idx[t]] = -bfs.dsf_dtt;
                if (v_idx[f] >= 0) rhs_sf[n_ns + v_idx[f]] = -bfs.dsf_dvf;
                if (v_idx[t] >= 0) rhs_sf[n_ns + v_idx[t]] = -bfs.dsf_dvt;
                if (j_t_lu.solve(rhs_sf, u_sf)) {
                    detail_v19::LinearConstraint cf;
                    cf.a.assign(m, 0.0);
                    for (int a = 0; a < m; ++a) {
                        const int gb = work.gens[ctrl_gens[a]].bus;
                        cf.a[a] = (gb == slack_bus) ? 0.0 : -u_sf[theta_idx[gb]];
                    }
                    cf.rhs = br.rate_a_mva - bfs.sf_mva;
                    cf.tag_kind = 1;
                    cf.tag_idx = l;
                    cons.push_back(std::move(cf));
                }
            }

            if (bfs.st_mva > 0.65 * br.rate_a_mva || mu_t[l] > 0.0) {
                std::vector<double> rhs_st(dim, 0.0), u_st;
                if (theta_idx[f] >= 0) rhs_st[theta_idx[f]] = -bfs.dst_dtf;
                if (theta_idx[t] >= 0) rhs_st[theta_idx[t]] = -bfs.dst_dtt;
                if (v_idx[f] >= 0) rhs_st[n_ns + v_idx[f]] = -bfs.dst_dvf;
                if (v_idx[t] >= 0) rhs_st[n_ns + v_idx[t]] = -bfs.dst_dvt;
                if (j_t_lu.solve(rhs_st, u_st)) {
                    detail_v19::LinearConstraint ct;
                    ct.a.assign(m, 0.0);
                    for (int a = 0; a < m; ++a) {
                        const int gb = work.gens[ctrl_gens[a]].bus;
                        ct.a[a] = (gb == slack_bus) ? 0.0 : -u_st[theta_idx[gb]];
                    }
                    ct.rhs = br.rate_a_mva - bfs.st_mva;
                    ct.tag_kind = 2;
                    ct.tag_idx = l;
                    cons.push_back(std::move(ct));
                }
            }
        }

        std::vector<double> d_step, lam_qp;
        if (!detail_v19::solve_small_convex_qp(m, H, g_vec, cons, d_step, lam_qp)) {
            break;
        }

        mu_f.assign(nl, 0.0);
        mu_t.assign(nl, 0.0);
        nu_slack_max = 0.0;
        nu_slack_min = 0.0;
        for (size_t k = 0; k < cons.size(); ++k) {
            if (cons[k].tag_kind == 1) mu_f[cons[k].tag_idx] = lam_qp[k];
            if (cons[k].tag_kind == 2) mu_t[cons[k].tag_idx] = lam_qp[k];
            if (cons[k].tag_kind == 3) nu_slack_max = lam_qp[k];
            if (cons[k].tag_kind == 4) nu_slack_min = lam_qp[k];
        }

        double max_step = 0.0;
        for (int a = 0; a < m; ++a) max_step = std::max(max_step, std::abs(d_step[a]));

        if (max_step < 1e-11 && max_therm_viol < 1e-10) {
            break;
        }

        // Apply step with simple trust clamp (max 30 MW per iteration) for smooth AC convergence
        double scale = 1.0;
        if (max_step > 30.0) scale = 30.0 / max_step;
        for (int a = 0; a < m; ++a) {
            auto& ga = work.gens[ctrl_gens[a]];
            ga.pg_mw = std::clamp(ga.pg_mw + scale * d_step[a], ga.p_min, ga.p_max);
        }
    }

    // Final exact AC power flow & exact LMP decomposition at converged dispatch
    pf = solve_v1_sparse_nr(work, NRConfig{30, 1e-13, false});

    // Populate explicit Pg_mw and Qg_mvar from exact AC power flow
    OracleOptions resolve_opts;
    resolve_opts.mismatch_tol_pu = 1e-10;
    resolve_opts.enforce_voltage_bounds = false;
    resolve_opts.enforce_gen_bounds = false;
    resolve_opts.enforce_thermal_limits = false;
    resolve_opts.check_explicit_gen_dispatch = false;
    const OracleReport r0 = oracle::verify(work, pf, resolve_opts);
    pf.Pg_mw = r0.resolved_Pg_mw;
    pf.Qg_mvar = r0.resolved_Qg_mvar;

    // Recompute J_PF^T at final converged point for exact LMP decomposition
    std::vector<double> J_T(static_cast<size_t>(dim) * dim, 0.0);
    std::vector<double> grad_Pr(dim, 0.0);
    for (int i = 0; i < n; ++i) {
        const double vi = pf.V[i];
        const double ti = pf.theta[i];
        const double pi = r0.P_calc_pu[i];
        const double qi = r0.Q_calc_pu[i];
        const double gii = G[static_cast<size_t>(i) * n + i];
        const double bii = B[static_cast<size_t>(i) * n + i];

        for (int j = 0; j < n; ++j) {
            const double gij = G[static_cast<size_t>(i) * n + j];
            const double bij = B[static_cast<size_t>(i) * n + j];
            const double vj = pf.V[j];
            const double dt = ti - pf.theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);

            double dPi_dtj = 0.0, dPi_dvj = 0.0;
            if (i == j) {
                dPi_dtj = (-qi - vi * vi * bii) * Sbase;
                dPi_dvj = (pi / vi + vi * gii) * Sbase;
            } else {
                dPi_dtj = vi * vj * (gij * s - bij * c) * Sbase;
                dPi_dvj = vi * (gij * c + bij * s) * Sbase;
            }
            if (i == slack_bus) {
                if (theta_idx[j] >= 0) grad_Pr[theta_idx[j]] = dPi_dtj;
                if (v_idx[j] >= 0) grad_Pr[n_ns + v_idx[j]] = dPi_dvj;
            } else {
                const int rp = theta_idx[i];
                if (theta_idx[j] >= 0) J_T[static_cast<size_t>(theta_idx[j]) * dim + rp] = dPi_dtj;
                if (v_idx[j] >= 0) J_T[static_cast<size_t>(n_ns + v_idx[j]) * dim + rp] = dPi_dvj;
            }

            if (v_idx[i] >= 0) {
                double dQi_dtj = 0.0, dQi_dvj = 0.0;
                if (i == j) {
                    dQi_dtj = (pi - vi * vi * gii) * Sbase;
                    dQi_dvj = (qi / vi - vi * bii) * Sbase;
                } else {
                    dQi_dtj = -vi * vj * (gij * c + bij * s) * Sbase;
                    dQi_dvj = vi * (gij * s - bij * c) * Sbase;
                }
                const int rq = n_ns + v_idx[i];
                if (theta_idx[j] >= 0) J_T[static_cast<size_t>(theta_idx[j]) * dim + rq] = dQi_dtj;
                if (v_idx[j] >= 0) J_T[static_cast<size_t>(n_ns + v_idx[j]) * dim + rq] = dQi_dvj;
            }
        }
    }

    j_t_lu.factor(dim, J_T);
    std::vector<double> rhs_loss(dim, 0.0), rhs_cong(dim, 0.0), u_loss, u_cong;
    for (int k = 0; k < dim; ++k) rhs_loss[k] = -grad_Pr[k];

    for (int l = 0; l < nl; ++l) {
        if (mu_f[l] <= 0.0 && mu_t[l] <= 0.0) continue;
        const auto& br = work.branches[l];
        const auto bfs = oracle_v10::compute_branch_flow_and_sens(
            br, Sbase, pf.V[br.from], pf.V[br.to], pf.theta[br.from], pf.theta[br.to]);
        const int f = br.from;
        const int t = br.to;
        if (mu_f[l] > 0.0) {
            if (theta_idx[f] >= 0) rhs_cong[theta_idx[f]] -= mu_f[l] * bfs.dsf_dtf;
            if (theta_idx[t] >= 0) rhs_cong[theta_idx[t]] -= mu_f[l] * bfs.dsf_dtt;
            if (v_idx[f] >= 0) rhs_cong[n_ns + v_idx[f]] -= mu_f[l] * bfs.dsf_dvf;
            if (v_idx[t] >= 0) rhs_cong[n_ns + v_idx[t]] -= mu_f[l] * bfs.dsf_dvt;
        }
        if (mu_t[l] > 0.0) {
            if (theta_idx[f] >= 0) rhs_cong[theta_idx[f]] -= mu_t[l] * bfs.dst_dtf;
            if (theta_idx[t] >= 0) rhs_cong[theta_idx[t]] -= mu_t[l] * bfs.dst_dtt;
            if (v_idx[f] >= 0) rhs_cong[n_ns + v_idx[f]] -= mu_t[l] * bfs.dst_dvf;
            if (v_idx[t] >= 0) rhs_cong[n_ns + v_idx[t]] -= mu_t[l] * bfs.dst_dvt;
        }
    }

    j_t_lu.solve(rhs_loss, u_loss);
    j_t_lu.solve(rhs_cong, u_cong);

    const double lam_e = 2.0 * work.gens[slack_gen].c2 * pf.Pg_mw[slack_gen] +
                         work.gens[slack_gen].c1 + nu_slack_max - nu_slack_min;
    sol.pf_sol = std::move(pf);
    sol.lambda_energy = lam_e;
    sol.mu_line_from = std::move(mu_f);
    sol.mu_line_to = std::move(mu_t);

    for (int i = 0; i < n; ++i) {
        const double alpha_i = (i == slack_bus) ? 1.0 : u_loss[theta_idx[i]];
        const double cong_i = (i == slack_bus) ? 0.0 : u_cong[theta_idx[i]];
        const double loss_i = (alpha_i - 1.0) * lam_e;
        sol.lmp_loss[i] = loss_i;
        sol.lmp_congestion[i] = cong_i;
        sol.lmp_total[i] = lam_e + cong_i + loss_i;
    }

    double load_pay = 0.0, gen_rev = 0.0, tot_cost = 0.0;
    for (int i = 0; i < n; ++i) {
        load_pay += sol.lmp_total[i] * work.buses[i].pd_mw;
    }
    for (int g = 0; g < ng; ++g) {
        if (!work.gens[g].in_service) continue;
        const double pg = sol.pf_sol.Pg_mw[g];
        gen_rev += sol.lmp_total[work.gens[g].bus] * pg;
        tot_cost += work.gens[g].c2 * pg * pg + work.gens[g].c1 * pg + work.gens[g].c0;
    }
    sol.reported_total_cost_hr = tot_cost;
    sol.reported_merchandising_surplus = load_pay - gen_rev;

    const auto t1 = std::chrono::steady_clock::now();
    sol.runtime_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return sol;
}

// ----------------------------------------------------------------------------
// 4-Core OpenMP 64-Load-Level LMP Price-Duration Sweep Benchmark
// ----------------------------------------------------------------------------
struct LmpSweepBenchmark {
    int num_levels = 64;
    int levels_oracle_passed = 0;
    double serial_ms = 0.0;
    double omp_ms = 0.0;
    double speedup_x = 0.0;
    double max_lmp_diff = 0.0;
    double min_avg_lmp = 0.0;
    double max_avg_lmp = 0.0;
    double avg_merchandising_surplus_hr = 0.0;
};

inline LmpSweepBenchmark benchmark_v19_lmp_sweep(int num_levels = 64,
                                                 int omp_threads = 4) {
    LmpSweepBenchmark bm;
    bm.num_levels = num_levels;
    const auto base_prob = make_ieee30_congested_lmp_problem();

    // Build 64 load levels (0.85x .. 1.10x of base load)
    std::vector<LmpOpfProblem> probs(num_levels, base_prob);
    for (int k = 0; k < num_levels; ++k) {
        const double frac = (num_levels > 1)
                                ? static_cast<double>(k) / static_cast<double>(num_levels - 1)
                                : 0.0;
        const double scale = 0.85 + 0.25 * frac;
        probs[k].require_congestion = false; // Lighter load levels may be uncongested
        for (auto& bus : probs[k].grid.buses) {
            bus.pd_mw *= scale;
            bus.qd_mvar *= scale;
        }
    }

    std::vector<double> serial_avg_lmp(num_levels, 0.0);
    std::vector<double> omp_avg_lmp(num_levels, 0.0);
    std::vector<LmpOpfSolution> omp_sols(num_levels);

    constexpr int REPS = 2;

    const auto ts0 = std::chrono::steady_clock::now();
    for (int r = 0; r < REPS; ++r) {
        for (int k = 0; k < num_levels; ++k) {
            const auto sol = solve_v19_ac_opf_lmp(probs[k]);
            double avg = 0.0;
            for (double v : sol.lmp_total) avg += v;
            serial_avg_lmp[k] = avg / static_cast<double>(sol.lmp_total.size());
        }
    }
    const auto ts1 = std::chrono::steady_clock::now();
    bm.serial_ms = std::chrono::duration<double, std::milli>(ts1 - ts0).count() / REPS;

    const auto tp0 = std::chrono::steady_clock::now();
    for (int r = 0; r < REPS; ++r) {
        #pragma omp parallel for schedule(static) num_threads(omp_threads)
        for (int k = 0; k < num_levels; ++k) {
            auto sol = solve_v19_ac_opf_lmp(probs[k]);
            double avg = 0.0;
            for (double v : sol.lmp_total) avg += v;
            omp_avg_lmp[k] = avg / static_cast<double>(sol.lmp_total.size());
            if (r == REPS - 1) omp_sols[k] = std::move(sol);
        }
    }
    const auto tp1 = std::chrono::steady_clock::now();
    bm.omp_ms = std::chrono::duration<double, std::milli>(tp1 - tp0).count() / REPS;
    bm.speedup_x = (bm.omp_ms > 0.0) ? (bm.serial_ms / bm.omp_ms) : 0.0;

    double min_l = std::numeric_limits<double>::infinity();
    double max_l = -std::numeric_limits<double>::infinity();
    double max_diff = 0.0;
    double sum_surp = 0.0;
    int passed = 0;
    for (int k = 0; k < num_levels; ++k) {
        const auto rep = oracle_v10::verify_ac_opf_lmp(probs[k], omp_sols[k]);
        if (rep.all_ok) passed++;
        max_diff = std::max(max_diff, std::abs(serial_avg_lmp[k] - omp_avg_lmp[k]));
        min_l = std::min(min_l, omp_avg_lmp[k]);
        max_l = std::max(max_l, omp_avg_lmp[k]);
        sum_surp += rep.verified_merchandising_surplus_hr;
    }
    bm.levels_oracle_passed = passed;
    bm.max_lmp_diff = max_diff;
    bm.min_avg_lmp = min_l;
    bm.max_avg_lmp = max_l;
    bm.avg_merchandising_surplus_hr = sum_surp / static_cast<double>(num_levels);
    return bm;
}

} // namespace solvers
} // namespace northstar
