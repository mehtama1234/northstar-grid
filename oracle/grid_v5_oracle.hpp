#pragma once

// ============================================================================
// NorthStar-Grid v5.0.0 — Frozen External Voltage-Stability (CPF) &
//                         Stochastic Multi-Scenario AC-OPF Oracle
// Independent verifier for:
//   1. Continuation Power Flow (CPF) & Voltage Collapse Margin:
//      - Independently builds exact dense Y_bus via frozen v1 oracle
//      - Verifies every traced point (lambda_k, V_k, theta_k) along the P-V
//        nose curve satisfies exact scaled Kirchhoff AC power flow (< 1e-10 p.u.)
//      - Verifies strictly monotonic loading from lambda_0 = 1.0 up to nose
//        point lambda_max > 1.0
//      - Independently tests lambda_max + delta via a self-contained damped
//        Newton-Raphson solver to verify lambda_max + delta is beyond collapse
//        (non-convergent / singular) while lambda_max is strictly AC-feasible
//      - Verifies exact MW stability margin and weakest bus voltage at nose
//   2. Stochastic Multi-Scenario AC-OPF Verifier:
//      - Independently verifies base dispatch P_g^(0) AND ALL S scenario
//        recourse dispatches P_g^(s) via frozen v1 oracle::verify
//        (Kirchhoff < 1e-8 p.u., thermal MVA, bus voltage, gen P/Q bounds)
//      - Verifies recourse ramp constraints |P_g^(s) - P_g^(0)| <= R_max[g]
//      - Verifies scenario probabilities sum to 1.0 and exact expected cost
//        E[Cost] and tail risk CVaR_95 (< 1e-6)
//
// SHA-256 locked in oracle/ORACLE_V5.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace northstar {

// ----------------------------------------------------------------------------
// 1. Continuation Power Flow (CPF) Data Structures
// ----------------------------------------------------------------------------

struct CPFPoint {
    double lambda = 1.0;          // Loading scale factor (1.0 = base load)
    std::vector<double> V;        // Bus voltage magnitudes (p.u.)
    std::vector<double> theta;    // Bus voltage angles (rad)
};

struct CPFResult {
    std::string grid_name;
    std::vector<CPFPoint> points; // Traced upper-branch P-V curve from lambda=1.0 to lambda_max
    double lambda_max = 1.0;      // Saddle-node bifurcation nose loading factor
    double base_load_mw = 0.0;    // Base total active load (MW)
    double max_load_mw = 0.0;     // Maximum loadability lambda_max * base_load_mw (MW)
    double margin_mw = 0.0;       // Stability margin (lambda_max - 1.0) * base_load_mw (MW)
    int weakest_bus = -1;         // Bus with minimum voltage magnitude at lambda_max
    double weakest_v_pu = 0.0;    // Minimum voltage magnitude at lambda_max (p.u.)
    double runtime_ms = 0.0;      // Optional solver runtime (ms)
};

struct CPFOracleOptions {
    double mismatch_tol_pu = 1e-10;   // Exact scaled Kirchhoff tolerance per traced point
    double beyond_nose_delta = 0.02;  // Loading increment beyond lambda_max to verify collapse
    double mw_tol = 1e-4;             // Tolerance on base/max/margin MW
    double v_tol = 1e-6;              // Tolerance on weakest bus voltage
    double setpoint_tol = 1e-9;       // Tolerance on PV/Slack voltage & Slack angle
    int min_points = 5;               // Minimum traced points along P-V curve
};

struct CPFOracleReport {
    bool valid_inputs = false;
    bool monotonic_ok = false;
    bool kirchhoff_ok = false;
    bool beyond_collapse_ok = false;
    bool margin_ok = false;
    bool weakest_bus_ok = false;
    bool all_ok = false;

    int num_points = 0;
    int worst_point_idx = -1;
    double max_mismatch_pu = std::numeric_limits<double>::infinity();
    double nose_mismatch_pu = std::numeric_limits<double>::infinity();
    double lambda_max_verified = 0.0;
    double beyond_test_lambda = 0.0;
    double beyond_test_residual_pu = std::numeric_limits<double>::infinity();
    double base_load_mw_calc = 0.0;
    double max_load_mw_calc = 0.0;
    double margin_mw_calc = 0.0;
    int weakest_bus_calc = -1;
    double weakest_v_pu_calc = 0.0;
};

// ----------------------------------------------------------------------------
// 2. Stochastic Multi-Scenario AC-OPF Data Structures
// ----------------------------------------------------------------------------

struct StochasticScenario {
    std::string name;
    double probability = 0.0; // Strictly positive; all scenarios must sum to 1.0
    Grid scenario_grid;       // Grid with scenario-specific loads/injections
};

struct StochasticOPFSolution {
    std::vector<double> base_pg_mw;                   // Base dispatch P_g^(0) (MW), size ng
    std::vector<double> base_vg_pu;                   // Optional base Vg setpoints (p.u.), size ng or 0
    PowerFlowSolution base_sol;                       // Base AC power flow solution

    std::vector<std::vector<double>> scenario_pg_mw;  // Recourse dispatch P_g^(s) (MW), size S x ng
    std::vector<std::vector<double>> scenario_vg_pu;  // Optional recourse Vg setpoints, size S x ng or 0
    std::vector<PowerFlowSolution> scenario_sols;     // Recourse AC power flow solutions, size S

    double reported_expected_cost = 0.0;              // Solver-reported E[Cost] ($/hr)
    double reported_cvar_95 = 0.0;                    // Solver-reported CVaR_95 ($/hr)
};

struct StochasticOracleOptions {
    double mismatch_tol_pu = 1e-8;
    double v_tol_pu = 1e-6;
    double gen_tol_mw = 1e-4;
    double thermal_tol_mva = 1e-4;
    double ramp_tol_mw = 1e-4;
    double cost_tol = 1e-6;       // Exact E[Cost] and CVaR_95 verification tolerance
    double prob_tol = 1e-9;       // Tolerance on sum(prob) == 1.0
    double cvar_alpha = 0.95;     // Tail confidence level (0.95 => worst 5% tail)
};

struct StochasticOracleReport {
    bool valid_inputs = false;
    bool probabilities_ok = false;
    bool base_oracle_ok = false;
    bool all_scenarios_ok = false;
    bool ramp_limits_ok = false;
    bool expected_cost_ok = false;
    bool cvar_ok = false;
    bool all_ok = false;

    int num_scenarios = 0;
    int scenarios_passed = 0;
    int ramp_violations = 0;
    int thermal_violations = 0;
    int voltage_violations = 0;
    int gen_violations = 0;

    double worst_mismatch_pu = 0.0;
    double max_ramp_used_mw = 0.0;
    double max_ramp_excess_mw = 0.0;
    double base_cost_calc = 0.0;
    double expected_cost_calc = 0.0;
    double cvar_95_calc = 0.0;
    double expected_cost_err = std::numeric_limits<double>::infinity();
    double cvar_95_err = std::numeric_limits<double>::infinity();

    OracleReport base_report;
    std::vector<OracleReport> scenario_reports;
    std::vector<double> scenario_costs;
};

namespace oracle_v5 {

// ----------------------------------------------------------------------------
// Internal Helpers (Zero External Dependencies)
// ----------------------------------------------------------------------------
namespace detail {

inline bool dense_solve_lu(int m, std::vector<double>& A, std::vector<double>& b) {
    if (m <= 0) return true;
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
        if (!std::isfinite(max_val) || max_val < 1e-13) return false;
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
        double sum = b[i];
        for (int j = i + 1; j < m; ++j) {
            sum -= A[static_cast<size_t>(i) * m + j] * b[j];
        }
        b[i] = sum / A[static_cast<size_t>(i) * m + i];
        if (!std::isfinite(b[i])) return false;
    }
    return true;
}

// Compute exact scaled Kirchhoff max mismatch at loading factor lambda
inline double eval_scaled_kirchhoff_mismatch(const Grid& grid,
                                             const std::vector<double>& G,
                                             const std::vector<double>& B,
                                             const std::vector<double>& Pg_bus_base_mw,
                                             const std::vector<double>& Qg_bus_base_mvar,
                                             double lambda,
                                             const std::vector<double>& V,
                                             const std::vector<double>& theta,
                                             std::vector<double>& P_calc,
                                             std::vector<double>& Q_calc) {
    const int n = static_cast<int>(grid.buses.size());
    P_calc.assign(n, 0.0);
    Q_calc.assign(n, 0.0);

    for (int i = 0; i < n; ++i) {
        double pi = 0.0;
        double qi = 0.0;
        const double vi = V[i];
        const double ti = theta[i];
        const size_t row = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[row + j];
            const double bij = B[row + j];
            if (gij == 0.0 && bij == 0.0) continue;
            const double dt = ti - theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vivj = vi * V[j];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }
        P_calc[i] = pi;
        Q_calc[i] = qi;
    }

    double max_mis = 0.0;
    for (int i = 0; i < n; ++i) {
        const auto& bus = grid.buses[i];
        if (bus.type == BusType::SLACK) continue;
        const double p_spec = lambda * (Pg_bus_base_mw[i] - bus.pd_mw) / grid.base_mva;
        max_mis = std::max(max_mis, std::abs(p_spec - P_calc[i]));
        if (bus.type == BusType::PQ) {
            const double q_spec = (Qg_bus_base_mvar[i] - lambda * bus.qd_mvar) / grid.base_mva;
            max_mis = std::max(max_mis, std::abs(q_spec - Q_calc[i]));
        }
    }
    return max_mis;
}

// Independent damped Newton-Raphson feasibility probe at lambda_test
// Returns true iff an AC-feasible solution exists (< 1e-8 p.u., finite V > 0.05)
inline bool probe_ac_feasible_at_lambda(const Grid& grid,
                                        const std::vector<double>& G,
                                        const std::vector<double>& B,
                                        const std::vector<double>& Pg_bus_base_mw,
                                        const std::vector<double>& Qg_bus_base_mvar,
                                        double lambda_test,
                                        const std::vector<double>& V_start,
                                        const std::vector<double>& theta_start,
                                        double& out_best_residual) {
    const int n = static_cast<int>(grid.buses.size());
    std::vector<int> p_idx(n, -1), q_idx(n, -1);
    int np = 0;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type != BusType::SLACK) p_idx[i] = np++;
    }
    int nq = 0;
    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::PQ) q_idx[i] = np + (nq++);
    }
    const int m = np + nq;
    if (m == 0) {
        out_best_residual = 0.0;
        return true;
    }

    std::vector<double> V = V_start;
    std::vector<double> theta = theta_start;
    std::vector<double> P_calc, Q_calc;
    out_best_residual = std::numeric_limits<double>::infinity();

    std::vector<double> J(static_cast<size_t>(m) * m, 0.0);
    std::vector<double> rhs(m, 0.0);

    for (int iter = 0; iter < 30; ++iter) {
        double mis = eval_scaled_kirchhoff_mismatch(
            grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar, lambda_test, V, theta, P_calc, Q_calc);
        if (!std::isfinite(mis)) return false;
        out_best_residual = std::min(out_best_residual, mis);
        if (mis < 1e-8) {
            bool pos_ok = true;
            for (int i = 0; i < n; ++i) {
                if (!std::isfinite(V[i]) || V[i] <= 0.05) pos_ok = false;
            }
            if (pos_ok) return true;
        }

        // Assemble dense Jacobian J = d(P_calc, Q_calc)/d(theta, V) and rhs = spec - calc
        std::fill(J.begin(), J.end(), 0.0);
        std::fill(rhs.begin(), rhs.end(), 0.0);

        for (int i = 0; i < n; ++i) {
            const auto& bus = grid.buses[i];
            if (bus.type == BusType::SLACK) continue;
            const int ri_p = p_idx[i];
            const double p_spec = lambda_test * (Pg_bus_base_mw[i] - bus.pd_mw) / grid.base_mva;
            rhs[ri_p] = p_spec - P_calc[i];

            const int ri_q = q_idx[i];
            if (ri_q >= 0) {
                const double q_spec = (Qg_bus_base_mvar[i] - lambda_test * bus.qd_mvar) / grid.base_mva;
                rhs[ri_q] = q_spec - Q_calc[i];
            }

            const double vi = V[i];
            const double ti = theta[i];
            const size_t yrow = static_cast<size_t>(i) * n;

            for (int j = 0; j < n; ++j) {
                const double gij = G[yrow + j];
                const double bij = B[yrow + j];
                if (i == j) {
                    J[static_cast<size_t>(ri_p) * m + ri_p] = -Q_calc[i] - bij * vi * vi;
                    if (ri_q >= 0) {
                        J[static_cast<size_t>(ri_p) * m + ri_q] = P_calc[i] / vi + gij * vi;
                        J[static_cast<size_t>(ri_q) * m + ri_p] = P_calc[i] - gij * vi * vi;
                        J[static_cast<size_t>(ri_q) * m + ri_q] = Q_calc[i] / vi - bij * vi;
                    }
                } else if (gij != 0.0 || bij != 0.0) {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt);
                    const double s = std::sin(dt);
                    const double vj = V[j];
                    const int cj_p = p_idx[j];
                    const int cj_q = q_idx[j];

                    if (cj_p >= 0) {
                        J[static_cast<size_t>(ri_p) * m + cj_p] = vi * vj * (gij * s - bij * c);
                        if (ri_q >= 0) {
                            J[static_cast<size_t>(ri_q) * m + cj_p] = -vi * vj * (gij * c + bij * s);
                        }
                    }
                    if (cj_q >= 0) {
                        J[static_cast<size_t>(ri_p) * m + cj_q] = vi * (gij * c + bij * s);
                        if (ri_q >= 0) {
                            J[static_cast<size_t>(ri_q) * m + cj_q] = vi * (gij * s - bij * c);
                        }
                    }
                }
            }
        }

        if (!dense_solve_lu(m, J, rhs)) return false;

        // Limit extreme step sizes for stability while preserving convergence if feasible
        double max_step = 0.0;
        for (int k = 0; k < m; ++k) max_step = std::max(max_step, std::abs(rhs[k]));
        double alpha = 1.0;
        if (max_step > 0.25) alpha = 0.25 / max_step;

        for (int i = 0; i < n; ++i) {
            if (p_idx[i] >= 0) theta[i] += alpha * rhs[p_idx[i]];
            if (q_idx[i] >= 0) V[i] += alpha * rhs[q_idx[i]];
            if (!std::isfinite(V[i]) || !std::isfinite(theta[i]) || V[i] <= 0.05 || V[i] > 2.5) {
                return false;
            }
        }
    }

    double final_mis = eval_scaled_kirchhoff_mismatch(
        grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar, lambda_test, V, theta, P_calc, Q_calc);
    if (std::isfinite(final_mis)) {
        out_best_residual = std::min(out_best_residual, final_mis);
    }
    return std::isfinite(final_mis) && (final_mis < 1e-8);
}

inline Grid apply_dispatch_to_grid(const Grid& base,
                                   const std::vector<double>& pg_mw,
                                   const std::vector<double>& vg_pu) {
    Grid g = base;
    const int ng = static_cast<int>(g.gens.size());
    for (int k = 0; k < ng; ++k) {
        if (!g.gens[k].in_service) continue;
        g.gens[k].pg_mw = pg_mw[k];
        if (!vg_pu.empty()) {
            g.gens[k].vg_pu = vg_pu[k];
            const int b = g.gens[k].bus;
            if (b >= 0 && b < static_cast<int>(g.buses.size()) &&
                g.buses[b].type != BusType::PQ) {
                g.buses[b].v_init = vg_pu[k];
            }
        }
    }
    return g;
}

} // namespace detail

// ----------------------------------------------------------------------------
// 1. Verify Continuation Power Flow (CPF) & Voltage Collapse Margin
// ----------------------------------------------------------------------------
inline CPFOracleReport verify_cpf(const Grid& base_grid,
                                  const CPFResult& cpf,
                                  const CPFOracleOptions& opts = CPFOracleOptions{}) {
    CPFOracleReport rep;
    const int n = static_cast<int>(base_grid.buses.size());
    const int ng = static_cast<int>(base_grid.gens.size());
    const int K = static_cast<int>(cpf.points.size());

    if (n == 0 || K < opts.min_points || opts.beyond_nose_delta <= 0.0) {
        return rep;
    }

    int slack_bus = -1;
    for (int i = 0; i < n; ++i) {
        if (base_grid.buses[i].type == BusType::SLACK) {
            slack_bus = i;
            break;
        }
    }
    if (slack_bus < 0) return rep;

    if (!std::isfinite(cpf.lambda_max) || !std::isfinite(cpf.base_load_mw) ||
        !std::isfinite(cpf.max_load_mw) || !std::isfinite(cpf.margin_mw) ||
        !std::isfinite(cpf.weakest_v_pu)) {
        return rep;
    }

    // Validate dimensions & finiteness of all traced points
    for (int k = 0; k < K; ++k) {
        const auto& pt = cpf.points[k];
        if (!std::isfinite(pt.lambda) ||
            static_cast<int>(pt.V.size()) != n ||
            static_cast<int>(pt.theta.size()) != n) {
            return rep;
        }
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(pt.V[i]) || !std::isfinite(pt.theta[i]) || pt.V[i] <= 0.0) {
                return rep;
            }
        }
    }
    rep.valid_inputs = true;
    rep.num_points = K;

    // 1. Check strictly monotonic loading from lambda_0 = 1.0 up to lambda_max > 1.0
    bool mono = (std::abs(cpf.points.front().lambda - 1.0) <= 1e-9) &&
                (cpf.lambda_max > 1.0) &&
                (std::abs(cpf.points.back().lambda - cpf.lambda_max) <= 1e-9);
    for (int k = 1; k < K; ++k) {
        if (cpf.points[k].lambda <= cpf.points[k - 1].lambda) {
            mono = false;
            break;
        }
    }
    rep.monotonic_ok = mono;
    rep.lambda_max_verified = cpf.points.back().lambda;

    // 2. Independently build dense Y_bus via frozen v1 oracle & aggregate base Pg/Qg
    std::vector<double> G, B;
    oracle::build_ybus_dense(base_grid, G, B);

    std::vector<double> Pg_bus_base_mw(n, 0.0);
    std::vector<double> Qg_bus_base_mvar(n, 0.0);
    for (int g = 0; g < ng; ++g) {
        if (!base_grid.gens[g].in_service) continue;
        const int b = base_grid.gens[g].bus;
        if (b >= 0 && b < n) {
            Pg_bus_base_mw[b] += base_grid.gens[g].pg_mw;
            Qg_bus_base_mvar[b] += base_grid.gens[g].qg_mvar;
        }
    }

    // 3. Verify EVERY traced point satisfies exact scaled Kirchhoff (< 1e-10 p.u.)
    //    and holds PV/Slack voltage setpoints & Slack reference angle
    double worst_mis = 0.0;
    int worst_idx = -1;
    bool setpoints_ok = true;
    std::vector<double> P_calc, Q_calc;

    for (int k = 0; k < K; ++k) {
        const auto& pt = cpf.points[k];
        if (std::abs(pt.theta[slack_bus] - base_grid.buses[slack_bus].va_init) > opts.setpoint_tol) {
            setpoints_ok = false;
        }
        for (int i = 0; i < n; ++i) {
            if (base_grid.buses[i].type != BusType::PQ) {
                if (std::abs(pt.V[i] - base_grid.buses[i].v_init) > opts.setpoint_tol) {
                    setpoints_ok = false;
                }
            }
        }
        const double mis = detail::eval_scaled_kirchhoff_mismatch(
            base_grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
            pt.lambda, pt.V, pt.theta, P_calc, Q_calc);
        if (mis > worst_mis) {
            worst_mis = mis;
            worst_idx = k;
        }
        if (k == K - 1) {
            rep.nose_mismatch_pu = mis;
        }
    }
    rep.max_mismatch_pu = worst_mis;
    rep.worst_point_idx = worst_idx;
    rep.kirchhoff_ok = setpoints_ok && std::isfinite(worst_mis) && (worst_mis < opts.mismatch_tol_pu);

    // 4. Verify lambda_max + delta is strictly beyond collapse (non-convergent / singular)
    rep.beyond_test_lambda = cpf.lambda_max + opts.beyond_nose_delta;
    double beyond_res = std::numeric_limits<double>::infinity();
    const bool beyond_feasible = detail::probe_ac_feasible_at_lambda(
        base_grid, G, B, Pg_bus_base_mw, Qg_bus_base_mvar,
        rep.beyond_test_lambda, cpf.points.back().V, cpf.points.back().theta, beyond_res);
    rep.beyond_test_residual_pu = beyond_res;
    rep.beyond_collapse_ok = (!beyond_feasible);

    // 5. Verify exact MW loadability & stability margin
    double base_load = 0.0;
    for (int i = 0; i < n; ++i) base_load += base_grid.buses[i].pd_mw;
    rep.base_load_mw_calc = base_load;
    rep.max_load_mw_calc = cpf.lambda_max * base_load;
    rep.margin_mw_calc = (cpf.lambda_max - 1.0) * base_load;

    rep.margin_ok = (std::abs(cpf.base_load_mw - rep.base_load_mw_calc) <= opts.mw_tol) &&
                    (std::abs(cpf.max_load_mw - rep.max_load_mw_calc) <= opts.mw_tol) &&
                    (std::abs(cpf.margin_mw - rep.margin_mw_calc) <= opts.mw_tol) &&
                    (rep.margin_mw_calc > 0.0);

    // 6. Verify weakest bus & voltage magnitude at nose point
    const auto& nose_pt = cpf.points.back();
    int w_bus = 0;
    double w_v = nose_pt.V[0];
    for (int i = 1; i < n; ++i) {
        if (nose_pt.V[i] < w_v) {
            w_v = nose_pt.V[i];
            w_bus = i;
        }
    }
    rep.weakest_bus_calc = w_bus;
    rep.weakest_v_pu_calc = w_v;
    rep.weakest_bus_ok = (cpf.weakest_bus == w_bus) &&
                         (std::abs(cpf.weakest_v_pu - w_v) <= opts.v_tol);

    rep.all_ok = rep.valid_inputs && rep.monotonic_ok && rep.kirchhoff_ok &&
                 rep.beyond_collapse_ok && rep.margin_ok && rep.weakest_bus_ok;
    return rep;
}

// ----------------------------------------------------------------------------
// 2. Verify Stochastic Multi-Scenario AC-OPF Solution
// ----------------------------------------------------------------------------
inline StochasticOracleReport verify_stochastic_opf(
    const Grid& base_grid,
    const std::vector<StochasticScenario>& scenarios,
    const std::vector<double>& ramp_max_mw,
    const StochasticOPFSolution& sol,
    const StochasticOracleOptions& opts = StochasticOracleOptions{}) {

    StochasticOracleReport rep;
    const int n = static_cast<int>(base_grid.buses.size());
    const int nl = static_cast<int>(base_grid.branches.size());
    const int ng = static_cast<int>(base_grid.gens.size());
    const int S = static_cast<int>(scenarios.size());

    if (n == 0 || ng == 0 || S == 0) return rep;
    if (static_cast<int>(ramp_max_mw.size()) != ng) return rep;
    if (static_cast<int>(sol.base_pg_mw.size()) != ng) return rep;
    if (!sol.base_vg_pu.empty() && static_cast<int>(sol.base_vg_pu.size()) != ng) return rep;
    if (static_cast<int>(sol.scenario_pg_mw.size()) != S ||
        static_cast<int>(sol.scenario_sols.size()) != S) {
        return rep;
    }
    if (!sol.scenario_vg_pu.empty() && static_cast<int>(sol.scenario_vg_pu.size()) != S) {
        return rep;
    }
    if (!std::isfinite(sol.reported_expected_cost) || !std::isfinite(sol.reported_cvar_95)) {
        return rep;
    }
    if (opts.cvar_alpha <= 0.0 || opts.cvar_alpha >= 1.0) return rep;

    for (int g = 0; g < ng; ++g) {
        if (!std::isfinite(ramp_max_mw[g]) || ramp_max_mw[g] < 0.0) return rep;
        if (!std::isfinite(sol.base_pg_mw[g])) return rep;
        if (!sol.base_vg_pu.empty() &&
            (!std::isfinite(sol.base_vg_pu[g]) || sol.base_vg_pu[g] <= 0.0)) {
            return rep;
        }
    }

    double prob_sum = 0.0;
    bool probs_positive = true;
    for (int s = 0; s < S; ++s) {
        const auto& sc = scenarios[s];
        if (!std::isfinite(sc.probability) || sc.probability <= 0.0) {
            probs_positive = false;
        }
        prob_sum += sc.probability;
        if (static_cast<int>(sc.scenario_grid.buses.size()) != n ||
            static_cast<int>(sc.scenario_grid.branches.size()) != nl ||
            static_cast<int>(sc.scenario_grid.gens.size()) != ng) {
            return rep;
        }
        if (static_cast<int>(sol.scenario_pg_mw[s].size()) != ng) return rep;
        for (int g = 0; g < ng; ++g) {
            if (!std::isfinite(sol.scenario_pg_mw[s][g])) return rep;
        }
        if (!sol.scenario_vg_pu.empty() && !sol.scenario_vg_pu[s].empty()) {
            if (static_cast<int>(sol.scenario_vg_pu[s].size()) != ng) return rep;
            for (int g = 0; g < ng; ++g) {
                if (!std::isfinite(sol.scenario_vg_pu[s][g]) || sol.scenario_vg_pu[s][g] <= 0.0) {
                    return rep;
                }
            }
        }
    }

    rep.valid_inputs = true;
    rep.num_scenarios = S;
    rep.probabilities_ok = probs_positive && (std::abs(prob_sum - 1.0) <= opts.prob_tol);

    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = opts.mismatch_tol_pu;
    pf_opts.v_tol_pu = opts.v_tol_pu;
    pf_opts.gen_tol_mw = opts.gen_tol_mw;
    pf_opts.thermal_tol_mva = opts.thermal_tol_mva;
    pf_opts.enforce_voltage_bounds = true;
    pf_opts.enforce_gen_bounds = true;
    pf_opts.enforce_thermal_limits = true;

    // 1. Verify base dispatch P_g^(0) via frozen v1 oracle::verify
    Grid g_base = detail::apply_dispatch_to_grid(base_grid, sol.base_pg_mw, sol.base_vg_pu);
    rep.base_report = oracle::verify(g_base, sol.base_sol, pf_opts);
    rep.base_oracle_ok = rep.base_report.all_ok;
    rep.base_cost_calc = rep.base_report.total_cost_per_hr;
    rep.worst_mismatch_pu = rep.base_report.max_mismatch_pu;
    rep.thermal_violations += rep.base_report.thermal_violations;
    rep.voltage_violations += rep.base_report.voltage_violations;
    rep.gen_violations += rep.base_report.gen_p_violations + rep.base_report.gen_q_violations;

    const std::vector<double>& pg0 = rep.base_report.resolved_Pg_mw;

    // 2. Verify ALL S recourse scenarios via frozen v1 oracle::verify & check ramp limits
    rep.scenario_reports.resize(S);
    rep.scenario_costs.assign(S, 0.0);
    int passed = 0;
    int ramp_viols = 0;
    double max_ramp_used = 0.0;
    double max_ramp_exc = 0.0;

    for (int s = 0; s < S; ++s) {
        const std::vector<double> empty_vg;
        const std::vector<double>& vg_s =
            (!sol.scenario_vg_pu.empty()) ? sol.scenario_vg_pu[s] : empty_vg;
        Grid g_s = detail::apply_dispatch_to_grid(
            scenarios[s].scenario_grid, sol.scenario_pg_mw[s], vg_s);

        OracleReport srep = oracle::verify(g_s, sol.scenario_sols[s], pf_opts);
        rep.scenario_reports[s] = srep;
        rep.scenario_costs[s] = srep.total_cost_per_hr;

        if (srep.all_ok) passed++;
        if (std::isfinite(srep.max_mismatch_pu)) {
            rep.worst_mismatch_pu = std::max(rep.worst_mismatch_pu, srep.max_mismatch_pu);
        } else {
            rep.worst_mismatch_pu = std::numeric_limits<double>::infinity();
        }
        rep.thermal_violations += srep.thermal_violations;
        rep.voltage_violations += srep.voltage_violations;
        rep.gen_violations += srep.gen_p_violations + srep.gen_q_violations;

        // Check recourse ramp limits |P_g^(s) - P_g^(0)| <= R_max[g] on all in-service generators
        if (static_cast<int>(pg0.size()) == ng &&
            static_cast<int>(srep.resolved_Pg_mw.size()) == ng) {
            for (int g = 0; g < ng; ++g) {
                if (!base_grid.gens[g].in_service) continue;
                const double diff = std::abs(srep.resolved_Pg_mw[g] - pg0[g]);
                max_ramp_used = std::max(max_ramp_used, diff);
                const double exc = diff - ramp_max_mw[g];
                if (exc > opts.ramp_tol_mw) {
                    ramp_viols++;
                    max_ramp_exc = std::max(max_ramp_exc, exc);
                }
            }
        } else {
            ramp_viols++;
        }
    }

    rep.scenarios_passed = passed;
    rep.all_scenarios_ok = (passed == S);
    rep.ramp_violations = ramp_viols;
    rep.max_ramp_used_mw = max_ramp_used;
    rep.max_ramp_excess_mw = max_ramp_exc;
    rep.ramp_limits_ok = (ramp_viols == 0);

    // 3. Exact expected cost E[Cost] = sum_s p_s * Cost(s)
    double e_cost = 0.0;
    for (int s = 0; s < S; ++s) {
        e_cost += scenarios[s].probability * rep.scenario_costs[s];
    }
    rep.expected_cost_calc = e_cost;
    rep.expected_cost_err = std::abs(sol.reported_expected_cost - e_cost);
    rep.expected_cost_ok = std::isfinite(e_cost) && (rep.expected_cost_err < opts.cost_tol);

    // 4. Exact discrete CVaR_alpha (Rockafellar-Uryasev upper-tail expectation)
    std::vector<std::pair<double, double>> cost_prob;
    cost_prob.reserve(S);
    for (int s = 0; s < S; ++s) {
        cost_prob.emplace_back(rep.scenario_costs[s], scenarios[s].probability);
    }
    std::sort(cost_prob.begin(), cost_prob.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });

    const double tail_mass = 1.0 - opts.cvar_alpha;
    double rem = tail_mass;
    double tail_sum = 0.0;
    for (const auto& cp : cost_prob) {
        const double take = std::min(cp.second, rem);
        tail_sum += take * cp.first;
        rem -= take;
        if (rem <= 1e-15) break;
    }
    const double cvar_calc = tail_sum / tail_mass;
    rep.cvar_95_calc = cvar_calc;
    rep.cvar_95_err = std::abs(sol.reported_cvar_95 - cvar_calc);
    rep.cvar_ok = std::isfinite(cvar_calc) && (rep.cvar_95_err < opts.cost_tol);

    rep.all_ok = rep.valid_inputs && rep.probabilities_ok && rep.base_oracle_ok &&
                 rep.all_scenarios_ok && rep.ramp_limits_ok &&
                 rep.expected_cost_ok && rep.cvar_ok;
    return rep;
}

} // namespace oracle_v5
} // namespace northstar
