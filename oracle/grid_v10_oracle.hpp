#pragma once

// ============================================================================
// NorthStar-Grid v10.0.0 — Frozen External Physics Oracle (No Self-Grading)
// Independently verifies:
//   1. AC-OPF Locational Marginal Pricing (LMP) & FTR Revenue Adequacy (v19):
//      - Exact AC power-flow Kirchhoff balance (< 1e-11 p.u.) via frozen v1 oracle
//      - Voltage bounds, generator P/Q bounds, and branch thermal limits
//      - Independent AC power-flow Jacobian J_PF and branch flow gradients
//      - Exact LMP decomposition: LMP_i = lambda_energy + lambda_cong_i + lambda_loss_i
//        verified independently against J_PF^T dual solve (< 1e-10 $/MWh)
//      - KKT stationarity at every unconstrained generator (|LMP_g - c'_g(P_g)| < 1e-6)
//        and dual sign / bound consistency at constrained generators
//      - Dual feasibility (mu >= 0) & complementary slackness on binding thermal lines
//      - Non-negative Merchandising Surplus (FTR revenue adequacy >= -1e-6 $/hr)
//   2. Three-Phase Unbalanced Short-Circuit Fault Analysis (v20, IEC 60909):
//      - Independent construction of positive/negative/zero sequence admittance
//        matrices Y_bus^(0), Y_bus^(1), Y_bus^(2)
//      - Matrix inverse verification ||Y_bus^(s) * Z_bus^(s) - I||_inf < 1e-12
//      - Independent Fortescue symmetrical-component boundary equations for all
//        4 fault types (3PH, SLG, LL, DLG) at every bus:
//        * |I_f_sol - I_f_oracle| < 1e-11 p.u. (sequence & ABC phase currents)
//        * |V_abc_sol - V_abc_oracle| < 1e-11 p.u.
//        * Bolted-fault zero-voltage / zero-current boundary checks
//      - Independent IEC 60909 circuit-breaker interrupting-rating margin check
//
// SHA-256 locked in oracle/ORACLE_V10.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace northstar {

// ============================================================================
// Part A: AC-OPF LMP Decomposition & FTR Revenue Adequacy Structures (v19)
// ============================================================================

struct LmpOpfProblem {
    std::string name = "IEEE-30-Congested-LMP";
    Grid grid;
    double ac_mismatch_tol_pu = 1e-11;
    double lmp_decomp_tol = 1e-10;
    double kkt_stationarity_tol = 1e-6;
    double comp_slack_tol = 1e-5;
    double ftr_surplus_tol = -1e-6;
    bool require_congestion = true;
};

struct LmpOpfSolution {
    PowerFlowSolution pf_sol;                  // V, theta, Pg_mw, Qg_mvar
    double lambda_energy = 0.0;                // Reference (slack) bus energy price ($/MWh)
    std::vector<double> lmp_total;             // [nb] Total LMP ($/MWh)
    std::vector<double> lmp_congestion;        // [nb] Congestion component ($/MWh)
    std::vector<double> lmp_loss;              // [nb] Marginal loss component ($/MWh)
    std::vector<double> mu_line_from;          // [nl] Thermal dual on from-end S_f <= S_max ($/MVA-hr)
    std::vector<double> mu_line_to;            // [nl] Thermal dual on to-end S_t <= S_max ($/MVA-hr)
    double reported_total_cost_hr = 0.0;       // Total generation cost ($/hr)
    double reported_merchandising_surplus = 0.0; // Load payments - Gen payments ($/hr)
    double runtime_ms = 0.0;
};

struct LmpOpfOracleReport {
    bool valid_finite = false;
    bool ac_pf_ok = false;
    bool thermal_duals_ok = false;
    bool lmp_decomp_ok = false;
    bool kkt_stationarity_ok = false;
    bool ftr_adequate_ok = false;
    bool congestion_present = false;
    bool all_ok = false;

    double ac_max_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_lmp_sum_err = std::numeric_limits<double>::infinity();
    double max_lmp_oracle_err = std::numeric_limits<double>::infinity();
    double max_cong_oracle_err = std::numeric_limits<double>::infinity();
    double max_loss_oracle_err = std::numeric_limits<double>::infinity();
    double max_kkt_stationarity_err = std::numeric_limits<double>::infinity();
    double max_comp_slack_err = std::numeric_limits<double>::infinity();

    int binding_thermal_lines = 0;
    int unconstrained_gens = 0;
    double verified_total_cost_hr = 0.0;
    double verified_load_payment_hr = 0.0;
    double verified_gen_revenue_hr = 0.0;
    double verified_merchandising_surplus_hr = 0.0;
    double verified_congestion_rent_hr = 0.0;
    double verified_loss_surplus_hr = 0.0;
    double min_lmp = 0.0;
    double max_lmp = 0.0;
    double lmp_spread = 0.0;

    std::vector<double> verified_lmp;
    std::vector<double> verified_lmp_cong;
    std::vector<double> verified_lmp_loss;
};

// ============================================================================
// Part B: Symmetrical-Component 3-Phase Short-Circuit Structures (v20)
// ============================================================================

enum class FaultType : int {
    THREE_PHASE = 0, // Balanced 3-phase fault (3PH)
    SLG = 1,         // Single line-to-ground (Phase A)
    LL = 2,          // Line-to-line (Phases B-C)
    DLG = 3          // Double line-to-ground (Phases B-C-G)
};

struct ShortCircuitProblem {
    std::string name = "IEEE-30-IEC60909-Faults";
    Grid grid;
    double nominal_kv = 138.0;                 // Nominal transmission line-to-line kV
    double c_factor = 1.10;                    // IEC 60909 voltage factor c_max
    std::complex<double> z_fault_pu{0.0, 0.0}; // Fault impedance Z_f (0 => bolted fault)

    // Sequence impedance modeling parameters (on grid.base_mva)
    double gen_r1_pu = 0.010;
    double gen_x1_pu = 0.150;                  // Subtransient X''_d
    double gen_r2_pu = 0.012;
    double gen_x2_pu = 0.160;                  // Negative-sequence X_2
    double gen_r0_pu = 0.005;
    double gen_x0_pu = 0.060;                  // Zero-sequence X_0
    double gen_rn_pu = 0.010;                  // Neutral grounding resistance R_n
    double gen_xn_pu = 0.020;                  // Neutral grounding reactance X_n

    double line_r0_mult = 2.5;                 // Overhead line R0 / R1
    double line_x0_mult = 3.0;                 // Overhead line X0 / X1
    double line_b0_mult = 0.6;                 // Overhead line B0 / B1

    std::vector<double> breaker_rating_ka;     // [nb] Circuit-breaker interrupting rating (kA)
};

struct BusFaultResult {
    int bus = 0;
    FaultType type = FaultType::THREE_PHASE;
    std::array<std::complex<double>, 3> I_seq_pu{};   // {I0, I1, I2} (p.u.)
    std::array<std::complex<double>, 3> I_abc_pu{};   // {Ia, Ib, Ic} (p.u.)
    std::array<std::complex<double>, 3> V_seq_pu{};   // {V0, V1, V2} at faulted bus (p.u.)
    std::array<std::complex<double>, 3> V_abc_pu{};   // {Va, Vb, Vc} at faulted bus (p.u.)
    double max_phase_i_pu = 0.0;
    double max_phase_i_ka = 0.0;
    double fault_mva = 0.0;
};

struct BusBreakerSummary {
    int bus = 0;
    double max_fault_ka = 0.0;
    FaultType governing_fault = FaultType::THREE_PHASE;
    double breaker_rating_ka = 40.0;
    double duty_pct = 0.0;
    double margin_ka = 0.0;
    bool adequate = false;
};

struct ShortCircuitSolution {
    int num_buses = 0;
    std::vector<std::complex<double>> Z0_dense; // [nb * nb]
    std::vector<std::complex<double>> Z1_dense; // [nb * nb]
    std::vector<std::complex<double>> Z2_dense; // [nb * nb]
    std::vector<BusFaultResult> faults;         // [nb * 4]
    std::vector<BusBreakerSummary> breakers;    // [nb]
    double runtime_ms = 0.0;
};

struct ShortCircuitOracleReport {
    bool valid_finite = false;
    bool zbus_inverse_ok = false;
    bool fault_currents_ok = false;
    bool phase_voltages_ok = false;
    bool bolted_boundary_ok = false;
    bool breaker_ratings_ok = false;
    bool all_breakers_adequate = false;
    bool all_ok = false;

    double z0_inv_err = std::numeric_limits<double>::infinity();
    double z1_inv_err = std::numeric_limits<double>::infinity();
    double z2_inv_err = std::numeric_limits<double>::infinity();
    double max_zbus_inv_err = std::numeric_limits<double>::infinity();

    double max_seq_i_err_pu = std::numeric_limits<double>::infinity();
    double max_abc_i_err_pu = std::numeric_limits<double>::infinity();
    double max_abc_v_err_pu = std::numeric_limits<double>::infinity();
    double max_bolted_boundary_err_pu = std::numeric_limits<double>::infinity();
    double max_breaker_ka_err = std::numeric_limits<double>::infinity();

    int total_faults_checked = 0;
    int faults_passed = 0;
    int breaker_violations = 0;

    double system_max_fault_ka = 0.0;
    int worst_fault_bus = -1;
    FaultType worst_fault_type = FaultType::THREE_PHASE;
    double max_breaker_duty_pct = 0.0;
    double min_breaker_margin_ka = std::numeric_limits<double>::infinity();
};

namespace oracle_v10 {

// ----------------------------------------------------------------------------
// Internal Dense Real Linear Solver (Gaussian Elimination w/ Partial Pivoting)
// ----------------------------------------------------------------------------
inline bool solve_dense_real(int n,
                             std::vector<double> A,
                             std::vector<double> b,
                             std::vector<double>& x) {
    if (n <= 0) {
        x.clear();
        return true;
    }
    for (int col = 0; col < n; ++col) {
        int piv = col;
        double max_abs = std::abs(A[static_cast<size_t>(col) * n + col]);
        for (int r = col + 1; r < n; ++r) {
            const double v = std::abs(A[static_cast<size_t>(r) * n + col]);
            if (v > max_abs) {
                max_abs = v;
                piv = r;
            }
        }
        if (!std::isfinite(max_abs) || max_abs < 1e-15) return false;
        if (piv != col) {
            for (int c = col; c < n; ++c) {
                std::swap(A[static_cast<size_t>(col) * n + c],
                          A[static_cast<size_t>(piv) * n + c]);
            }
            std::swap(b[col], b[piv]);
        }
        const double diag = A[static_cast<size_t>(col) * n + col];
        for (int r = col + 1; r < n; ++r) {
            const double f = A[static_cast<size_t>(r) * n + col] / diag;
            if (f == 0.0) continue;
            A[static_cast<size_t>(r) * n + col] = 0.0;
            for (int c = col + 1; c < n; ++c) {
                A[static_cast<size_t>(r) * n + c] -= f * A[static_cast<size_t>(col) * n + c];
            }
            b[r] -= f * b[col];
        }
    }
    x.assign(n, 0.0);
    for (int r = n - 1; r >= 0; --r) {
        double sum = b[r];
        for (int c = r + 1; c < n; ++c) {
            sum -= A[static_cast<size_t>(r) * n + c] * x[c];
        }
        const double diag = A[static_cast<size_t>(r) * n + r];
        if (!std::isfinite(diag) || std::abs(diag) < 1e-15) return false;
        x[r] = sum / diag;
        if (!std::isfinite(x[r])) return false;
    }
    return true;
}

// ----------------------------------------------------------------------------
// Helper: Exact Branch Apparent-Power Flows (MVA) & Analytical Gradients
// w.r.t. (theta_0..theta_{n-1}, V_0..V_{n-1})
// ----------------------------------------------------------------------------
struct BranchFlowSens {
    double sf_mva = 0.0;
    double st_mva = 0.0;
    // Partial derivatives of S_f (MVA) and S_t (MVA) w.r.t. (theta_f, theta_t, V_f, V_t)
    double dsf_dtf = 0.0, dsf_dtt = 0.0, dsf_dvf = 0.0, dsf_dvt = 0.0;
    double dst_dtf = 0.0, dst_dtt = 0.0, dst_dvf = 0.0, dst_dvt = 0.0;
};

inline BranchFlowSens compute_branch_flow_and_sens(const Branch& br,
                                                   double base_mva,
                                                   double vf,
                                                   double vt,
                                                   double tf,
                                                   double tt) {
    BranchFlowSens res;
    if (!br.in_service) return res;

    const std::complex<double> z(br.r, br.x);
    const std::complex<double> ys = std::complex<double>(1.0, 0.0) / z;
    const std::complex<double> ysh(0.0, 0.5 * br.b);
    const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
    const std::complex<double> a = std::polar(tap_mag, br.shift_rad);
    const double a2 = tap_mag * tap_mag;

    const std::complex<double> yff = (ys + ysh) / a2;
    const std::complex<double> yft = -ys / std::conj(a);
    const std::complex<double> ytf = -ys / a;
    const std::complex<double> ytt = ys + ysh;

    const double dt = tf - tt;
    const double c = std::cos(dt);
    const double s = std::sin(dt);

    // P_f + j Q_f = V_f * conj(yff * V_f + yft * V_t)
    // In p.u.:
    const double gff = yff.real(), bff = yff.imag();
    const double gft = yft.real(), bft = yft.imag();
    const double pf = vf * vf * gff + vf * vt * (gft * c + bft * s);
    const double qf = -vf * vf * bff + vf * vt * (gft * s - bft * c);
    const double sf_pu = std::hypot(pf, qf);
    res.sf_mva = sf_pu * base_mva;

    if (sf_pu > 1e-14) {
        const double dpf_dtf = vf * vt * (-gft * s + bft * c);
        const double dqf_dtf = vf * vt * (gft * c + bft * s);
        const double dpf_dvf = 2.0 * vf * gff + vt * (gft * c + bft * s);
        const double dqf_dvf = -2.0 * vf * bff + vt * (gft * s - bft * c);
        const double dpf_dvt = vf * (gft * c + bft * s);
        const double dqf_dvt = vf * (gft * s - bft * c);

        const double scale = base_mva / sf_pu;
        res.dsf_dtf = scale * (pf * dpf_dtf + qf * dqf_dtf);
        res.dsf_dtt = -res.dsf_dtf;
        res.dsf_dvf = scale * (pf * dpf_dvf + qf * dqf_dvf);
        res.dsf_dvt = scale * (pf * dpf_dvt + qf * dqf_dvt);
    }

    // P_t + j Q_t = V_t * conj(ytf * V_f + ytt * V_t)
    const double gtf = ytf.real(), btf = ytf.imag();
    const double gtt = ytt.real(), btt = ytt.imag();
    const double ct = c;
    const double st = -s; // cos(tt - tf) = cos(dt), sin(tt - tf) = -sin(dt)
    const double pt = vt * vt * gtt + vt * vf * (gtf * ct + btf * st);
    const double qt = -vt * vt * btt + vt * vf * (gtf * st - btf * ct);
    const double st_pu = std::hypot(pt, qt);
    res.st_mva = st_pu * base_mva;

    if (st_pu > 1e-14) {
        const double dpt_dtt = vt * vf * (-gtf * st + btf * ct);
        const double dqt_dtt = vt * vf * (gtf * ct + btf * st);
        const double dpt_dvt = 2.0 * vt * gtt + vf * (gtf * ct + btf * st);
        const double dqt_dvt = -2.0 * vt * btt + vf * (gtf * st - btf * ct);
        const double dpt_dvf = vt * (gtf * ct + btf * st);
        const double dqt_dvf = vt * (gtf * st - btf * ct);

        const double scale = base_mva / st_pu;
        res.dst_dtt = scale * (pt * dpt_dtt + qt * dqt_dtt);
        res.dst_dtf = -res.dst_dtt;
        res.dst_dvf = scale * (pt * dpt_dvf + qt * dqt_dvf);
        res.dst_dvt = scale * (pt * dpt_dvt + qt * dqt_dvt);
    }

    return res;
}

// ----------------------------------------------------------------------------
// Part A Verifier: Exact AC-OPF LMP & FTR Revenue Adequacy Oracle (v19)
// ----------------------------------------------------------------------------
inline LmpOpfOracleReport verify_ac_opf_lmp(const LmpOpfProblem& prob,
                                            const LmpOpfSolution& sol) {
    LmpOpfOracleReport rep;
    const Grid& grid = prob.grid;
    const int n = static_cast<int>(grid.buses.size());
    const int nl = static_cast<int>(grid.branches.size());
    const int ng = static_cast<int>(grid.gens.size());

    if (n <= 1 || ng <= 0) return rep;
    if (static_cast<int>(sol.lmp_total.size()) != n ||
        static_cast<int>(sol.lmp_congestion.size()) != n ||
        static_cast<int>(sol.lmp_loss.size()) != n ||
        static_cast<int>(sol.mu_line_from.size()) != nl ||
        static_cast<int>(sol.mu_line_to.size()) != nl) {
        return rep;
    }

    if (!std::isfinite(sol.lambda_energy) ||
        !std::isfinite(sol.reported_total_cost_hr) ||
        !std::isfinite(sol.reported_merchandising_surplus)) {
        return rep;
    }
    for (int i = 0; i < n; ++i) {
        if (!std::isfinite(sol.lmp_total[i]) ||
            !std::isfinite(sol.lmp_congestion[i]) ||
            !std::isfinite(sol.lmp_loss[i])) {
            return rep;
        }
    }
    for (int l = 0; l < nl; ++l) {
        if (!std::isfinite(sol.mu_line_from[l]) || !std::isfinite(sol.mu_line_to[l])) {
            return rep;
        }
    }
    rep.valid_finite = true;

    // 1. Verify exact AC Power Flow via frozen v1 oracle
    OracleOptions pf_opts;
    pf_opts.mismatch_tol_pu = prob.ac_mismatch_tol_pu;
    pf_opts.v_tol_pu = 1e-6;
    pf_opts.gen_tol_mw = 1e-4;
    pf_opts.thermal_tol_mva = 1e-3;
    pf_opts.enforce_voltage_bounds = true;
    pf_opts.enforce_gen_bounds = true;
    pf_opts.enforce_thermal_limits = true;
    pf_opts.check_explicit_gen_dispatch = true;

    const OracleReport pf_rep = oracle::verify(grid, sol.pf_sol, pf_opts);
    rep.ac_max_mismatch_pu = pf_rep.max_mismatch_pu;
    rep.ac_pf_ok = pf_rep.all_ok;
    rep.verified_total_cost_hr = pf_rep.total_cost_per_hr;
    if (!pf_rep.valid_finite) return rep;

    // Identify slack bus and non-slack / PQ indices
    int slack_bus = -1;
    std::vector<int> non_slack;
    std::vector<int> pq_buses;
    std::vector<int> theta_idx(n, -1);
    std::vector<int> v_idx(n, -1);

    for (int i = 0; i < n; ++i) {
        if (grid.buses[i].type == BusType::SLACK && slack_bus < 0) {
            slack_bus = i;
        } else {
            theta_idx[i] = static_cast<int>(non_slack.size());
            non_slack.push_back(i);
        }
        if (grid.buses[i].type == BusType::PQ) {
            v_idx[i] = static_cast<int>(pq_buses.size());
            pq_buses.push_back(i);
        }
    }
    if (slack_bus < 0) return rep;

    const int n_ns = static_cast<int>(non_slack.size());
    const int n_pq = static_cast<int>(pq_buses.size());
    const int dim = n_ns + n_pq;

    // 2. Independently build Y_bus and exact AC power-flow Jacobian J_PF (in MW/MVAr)
    std::vector<double> G, B;
    oracle::build_ybus_dense(grid, G, B);
    const double Sbase = grid.base_mva;

    std::vector<double> J_T(static_cast<size_t>(dim) * dim, 0.0);
    std::vector<double> grad_Pr(dim, 0.0); // d(P_calc_slack * Sbase) / dy

    for (int i = 0; i < n; ++i) {
        const double vi = sol.pf_sol.V[i];
        const double ti = sol.pf_sol.theta[i];
        const double pi = pf_rep.P_calc_pu[i];
        const double qi = pf_rep.Q_calc_pu[i];
        const double gii = G[static_cast<size_t>(i) * n + i];
        const double bii = B[static_cast<size_t>(i) * n + i];

        // Row i for P_i (MW)
        for (int j = 0; j < n; ++j) {
            const double gij = G[static_cast<size_t>(i) * n + j];
            const double bij = B[static_cast<size_t>(i) * n + j];
            const double vj = sol.pf_sol.V[j];
            const double dt = ti - sol.pf_sol.theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);

            double dPi_dtj = 0.0;
            double dPi_dvj = 0.0;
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
                const int row_p = theta_idx[i];
                if (theta_idx[j] >= 0) {
                    const int col_t = theta_idx[j];
                    J_T[static_cast<size_t>(col_t) * dim + row_p] = dPi_dtj;
                }
                if (v_idx[j] >= 0) {
                    const int col_v = n_ns + v_idx[j];
                    J_T[static_cast<size_t>(col_v) * dim + row_p] = dPi_dvj;
                }
            }

            // Row i for Q_i (MVAr) if bus i is PQ
            if (v_idx[i] >= 0) {
                double dQi_dtj = 0.0;
                double dQi_dvj = 0.0;
                if (i == j) {
                    dQi_dtj = (pi - vi * vi * gii) * Sbase;
                    dQi_dvj = (qi / vi - vi * bii) * Sbase;
                } else {
                    dQi_dtj = -vi * vj * (gij * c + bij * s) * Sbase;
                    dQi_dvj = vi * (gij * s - bij * c) * Sbase;
                }
                const int row_q = n_ns + v_idx[i];
                if (theta_idx[j] >= 0) {
                    const int col_t = theta_idx[j];
                    J_T[static_cast<size_t>(col_t) * dim + row_q] = dQi_dtj;
                }
                if (v_idx[j] >= 0) {
                    const int col_v = n_ns + v_idx[j];
                    J_T[static_cast<size_t>(col_v) * dim + row_q] = dQi_dvj;
                }
            }
        }
    }

    // 3. Verify branch thermal duals & complementary slackness, accumulate congestion gradient
    bool duals_nonneg = true;
    double max_cs = 0.0;
    int binding_cnt = 0;
    std::vector<double> grad_cong(dim, 0.0);

    for (int l = 0; l < nl; ++l) {
        const auto& br = grid.branches[l];
        const double muf = sol.mu_line_from[l];
        const double mut = sol.mu_line_to[l];
        if (muf < -1e-9 || mut < -1e-9) duals_nonneg = false;
        if (!br.in_service || br.rate_a_mva <= 0.0) {
            max_cs = std::max(max_cs, std::max(std::abs(muf), std::abs(mut)));
            continue;
        }

        const auto bfs = compute_branch_flow_and_sens(
            br, Sbase,
            sol.pf_sol.V[br.from], sol.pf_sol.V[br.to],
            sol.pf_sol.theta[br.from], sol.pf_sol.theta[br.to]);

        const double cs_f = std::abs(muf * (bfs.sf_mva - br.rate_a_mva));
        const double cs_t = std::abs(mut * (bfs.st_mva - br.rate_a_mva));
        max_cs = std::max(max_cs, std::max(cs_f, cs_t));

        if (muf > 1e-6 || mut > 1e-6) {
            binding_cnt++;
        }

        const int f = br.from;
        const int t = br.to;
        if (muf != 0.0) {
            if (theta_idx[f] >= 0) grad_cong[theta_idx[f]] += muf * bfs.dsf_dtf;
            if (theta_idx[t] >= 0) grad_cong[theta_idx[t]] += muf * bfs.dsf_dtt;
            if (v_idx[f] >= 0) grad_cong[n_ns + v_idx[f]] += muf * bfs.dsf_dvf;
            if (v_idx[t] >= 0) grad_cong[n_ns + v_idx[t]] += muf * bfs.dsf_dvt;
        }
        if (mut != 0.0) {
            if (theta_idx[f] >= 0) grad_cong[theta_idx[f]] += mut * bfs.dst_dtf;
            if (theta_idx[t] >= 0) grad_cong[theta_idx[t]] += mut * bfs.dst_dtt;
            if (v_idx[f] >= 0) grad_cong[n_ns + v_idx[f]] += mut * bfs.dst_dvf;
            if (v_idx[t] >= 0) grad_cong[n_ns + v_idx[t]] += mut * bfs.dst_dvt;
        }
    }
    rep.max_comp_slack_err = max_cs;
    rep.binding_thermal_lines = binding_cnt;
    rep.congestion_present = (binding_cnt > 0);
    rep.thermal_duals_ok = duals_nonneg && (max_cs <= prob.comp_slack_tol) &&
                           (!prob.require_congestion || rep.congestion_present);

    // 4. Independently solve J_PF^T * u_loss = -grad_Pr and J_PF^T * u_cong = -grad_cong
    std::vector<double> rhs_loss(dim, 0.0);
    std::vector<double> rhs_cong(dim, 0.0);
    for (int k = 0; k < dim; ++k) {
        rhs_loss[k] = -grad_Pr[k];
        rhs_cong[k] = -grad_cong[k];
    }

    std::vector<double> u_loss, u_cong;
    if (!solve_dense_real(dim, J_T, rhs_loss, u_loss) ||
        !solve_dense_real(dim, J_T, rhs_cong, u_cong)) {
        return rep;
    }

    const double lam_e = sol.lambda_energy;
    rep.verified_lmp.assign(n, 0.0);
    rep.verified_lmp_cong.assign(n, 0.0);
    rep.verified_lmp_loss.assign(n, 0.0);

    double max_sum_err = 0.0;
    double max_lmp_err = 0.0;
    double max_cong_err = 0.0;
    double max_loss_err = 0.0;
    double min_lmp = std::numeric_limits<double>::infinity();
    double max_lmp = -std::numeric_limits<double>::infinity();

    for (int i = 0; i < n; ++i) {
        double alpha_i = 1.0;
        double cong_i = 0.0;
        if (i != slack_bus) {
            alpha_i = u_loss[theta_idx[i]];
            cong_i = u_cong[theta_idx[i]];
        }
        const double loss_i = (alpha_i - 1.0) * lam_e;
        const double lmp_i = lam_e + cong_i + loss_i;

        rep.verified_lmp[i] = lmp_i;
        rep.verified_lmp_cong[i] = cong_i;
        rep.verified_lmp_loss[i] = loss_i;

        const double decomp_sum = sol.lambda_energy + sol.lmp_congestion[i] + sol.lmp_loss[i];
        max_sum_err = std::max(max_sum_err, std::abs(sol.lmp_total[i] - decomp_sum));
        max_lmp_err = std::max(max_lmp_err, std::abs(sol.lmp_total[i] - lmp_i));
        max_cong_err = std::max(max_cong_err, std::abs(sol.lmp_congestion[i] - cong_i));
        max_loss_err = std::max(max_loss_err, std::abs(sol.lmp_loss[i] - loss_i));

        min_lmp = std::min(min_lmp, lmp_i);
        max_lmp = std::max(max_lmp, lmp_i);
    }

    rep.max_lmp_sum_err = max_sum_err;
    rep.max_lmp_oracle_err = max_lmp_err;
    rep.max_cong_oracle_err = max_cong_err;
    rep.max_loss_oracle_err = max_loss_err;
    rep.min_lmp = min_lmp;
    rep.max_lmp = max_lmp;
    rep.lmp_spread = max_lmp - min_lmp;
    rep.lmp_decomp_ok = (max_sum_err <= prob.lmp_decomp_tol) &&
                        (max_lmp_err <= prob.lmp_decomp_tol) &&
                        (max_cong_err <= prob.lmp_decomp_tol) &&
                        (max_loss_err <= prob.lmp_decomp_tol);

    // 5. Verify KKT stationarity at every generator
    double max_kkt_err = 0.0;
    int unconstrained_cnt = 0;
    for (int g = 0; g < ng; ++g) {
        const auto& gen = grid.gens[g];
        if (!gen.in_service) continue;
        const double pg = pf_rep.resolved_Pg_mw[g];
        const double mc = 2.0 * gen.c2 * pg + gen.c1;
        const double lmp_g = rep.verified_lmp[gen.bus];

        const bool at_pmin = (pg <= gen.p_min + 1e-4);
        const bool at_pmax = (pg >= gen.p_max - 1e-4);
        if (!at_pmin && !at_pmax) {
            unconstrained_cnt++;
            max_kkt_err = std::max(max_kkt_err, std::abs(lmp_g - mc));
        } else if (at_pmax && !at_pmin) {
            // LMP_g >= mc (upper bound multiplier nu_max = LMP_g - mc >= 0)
            if (lmp_g < mc) max_kkt_err = std::max(max_kkt_err, mc - lmp_g);
        } else if (at_pmin && !at_pmax) {
            // LMP_g <= mc (lower bound multiplier nu_min = mc - LMP_g >= 0)
            if (lmp_g > mc) max_kkt_err = std::max(max_kkt_err, lmp_g - mc);
        }
    }
    rep.unconstrained_gens = unconstrained_cnt;
    rep.max_kkt_stationarity_err = max_kkt_err;
    rep.kkt_stationarity_ok = (unconstrained_cnt >= 1) &&
                              (max_kkt_err <= prob.kkt_stationarity_tol);

    // 6. Independently verify Merchandising Surplus & FTR Revenue Adequacy
    double load_pay = 0.0;
    double gen_rev = 0.0;
    double cong_rent = 0.0;
    double loss_surp = 0.0;
    for (int i = 0; i < n; ++i) {
        load_pay += rep.verified_lmp[i] * grid.buses[i].pd_mw;
        cong_rent += rep.verified_lmp_cong[i] * grid.buses[i].pd_mw;
        loss_surp += rep.verified_lmp_loss[i] * grid.buses[i].pd_mw;
    }
    for (int g = 0; g < ng; ++g) {
        if (!grid.gens[g].in_service) continue;
        const int b = grid.gens[g].bus;
        const double pg = pf_rep.resolved_Pg_mw[g];
        gen_rev += rep.verified_lmp[b] * pg;
        cong_rent -= rep.verified_lmp_cong[b] * pg;
        loss_surp -= rep.verified_lmp_loss[b] * pg;
    }

    rep.verified_load_payment_hr = load_pay;
    rep.verified_gen_revenue_hr = gen_rev;
    rep.verified_merchandising_surplus_hr = load_pay - gen_rev;
    rep.verified_congestion_rent_hr = cong_rent;
    rep.verified_loss_surplus_hr = loss_surp;

    const bool surplus_match =
        std::abs(sol.reported_merchandising_surplus - rep.verified_merchandising_surplus_hr) <= 1e-4;
    const bool cost_match =
        std::abs(sol.reported_total_cost_hr - rep.verified_total_cost_hr) <= 1e-4;
    rep.ftr_adequate_ok = (rep.verified_merchandising_surplus_hr >= prob.ftr_surplus_tol) &&
                          surplus_match && cost_match;

    rep.all_ok = rep.valid_finite && rep.ac_pf_ok && rep.thermal_duals_ok &&
                 rep.lmp_decomp_ok && rep.kkt_stationarity_ok && rep.ftr_adequate_ok;
    return rep;
}

// ============================================================================
// Part B Verifier: IEC 60909 / Symmetrical-Component 3-Phase Fault Oracle (v20)
// ============================================================================

inline void build_sequence_ybus(const ShortCircuitProblem& prob,
                                int seq, // 0, 1, or 2
                                std::vector<std::complex<double>>& Y) {
    const Grid& grid = prob.grid;
    const int n = static_cast<int>(grid.buses.size());
    Y.assign(static_cast<size_t>(n) * n, std::complex<double>(0.0, 0.0));

    // 1. Bus shunts
    for (int i = 0; i < n; ++i) {
        const double scale_b = (seq == 0) ? prob.line_b0_mult : 1.0;
        Y[static_cast<size_t>(i) * n + i] +=
            std::complex<double>(grid.buses[i].gs_mw / grid.base_mva,
                                 scale_b * grid.buses[i].bs_mvar / grid.base_mva);
    }

    // 2. Branches
    for (const auto& br : grid.branches) {
        if (!br.in_service) continue;
        const int f = br.from;
        const int t = br.to;
        if (f < 0 || f >= n || t < 0 || t >= n) continue;

        const bool is_xfmr = (std::abs(br.r) < 1e-12) || (std::abs(br.tap - 1.0) > 1e-9);
        double r_s = br.r;
        double x_s = br.x;
        double b_s = br.b;
        if (seq == 0 && !is_xfmr) {
            r_s *= prob.line_r0_mult;
            x_s *= prob.line_x0_mult;
            b_s *= prob.line_b0_mult;
        }
        const std::complex<double> z(r_s, x_s);
        const std::complex<double> ys = std::complex<double>(1.0, 0.0) / z;
        const std::complex<double> ysh(0.0, 0.5 * b_s);

        const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
        const double shift = (seq == 2) ? -br.shift_rad : ((seq == 0) ? 0.0 : br.shift_rad);
        const std::complex<double> a = std::polar(tap_mag, shift);
        const double a2 = tap_mag * tap_mag;

        const std::complex<double> yff = (ys + ysh) / a2;
        const std::complex<double> yft = -ys / std::conj(a);
        const std::complex<double> ytf = -ys / a;
        const std::complex<double> ytt = ys + ysh;

        Y[static_cast<size_t>(f) * n + f] += yff;
        Y[static_cast<size_t>(f) * n + t] += yft;
        Y[static_cast<size_t>(t) * n + f] += ytf;
        Y[static_cast<size_t>(t) * n + t] += ytt;
    }

    // 3. Generator sequence shunt admittances (subtransient / negative / solidly grounded zero)
    for (const auto& gen : grid.gens) {
        if (!gen.in_service) continue;
        if (gen.bus < 0 || gen.bus >= n) continue;
        std::complex<double> zg(0.0, 0.0);
        if (seq == 1) {
            zg = std::complex<double>(prob.gen_r1_pu, prob.gen_x1_pu);
        } else if (seq == 2) {
            zg = std::complex<double>(prob.gen_r2_pu, prob.gen_x2_pu);
        } else {
            zg = std::complex<double>(prob.gen_r0_pu + 3.0 * prob.gen_rn_pu,
                                      prob.gen_x0_pu + 3.0 * prob.gen_xn_pu);
        }
        Y[static_cast<size_t>(gen.bus) * n + gen.bus] += std::complex<double>(1.0, 0.0) / zg;
    }
}

inline double matrix_inverse_err_inf(int n,
                                     const std::vector<std::complex<double>>& Y,
                                     const std::vector<std::complex<double>>& Z) {
    double max_err = 0.0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            std::complex<double> sum(0.0, 0.0);
            for (int k = 0; k < n; ++k) {
                sum += Y[static_cast<size_t>(i) * n + k] * Z[static_cast<size_t>(k) * n + j];
            }
            const std::complex<double> target = (i == j) ? std::complex<double>(1.0, 0.0)
                                                         : std::complex<double>(0.0, 0.0);
            max_err = std::max(max_err, std::abs(sum - target));
        }
    }
    return max_err;
}

inline std::array<std::complex<double>, 3> seq_to_abc(
    const std::array<std::complex<double>, 3>& seq_vec) {
    static const std::complex<double> a(-0.5, 0.5 * std::sqrt(3.0));
    static const std::complex<double> a2(-0.5, -0.5 * std::sqrt(3.0));
    return {
        seq_vec[0] + seq_vec[1] + seq_vec[2],
        seq_vec[0] + a2 * seq_vec[1] + a * seq_vec[2],
        seq_vec[0] + a * seq_vec[1] + a2 * seq_vec[2]
    };
}

inline BusFaultResult compute_exact_bus_fault(int bus,
                                              FaultType type,
                                              std::complex<double> vf,
                                              std::complex<double> z0,
                                              std::complex<double> z1,
                                              std::complex<double> z2,
                                              std::complex<double> zf,
                                              double base_mva,
                                              double nominal_kv) {
    BusFaultResult r;
    r.bus = bus;
    r.type = type;

    std::complex<double> i0(0.0, 0.0), i1(0.0, 0.0), i2(0.0, 0.0);
    if (type == FaultType::THREE_PHASE) {
        i1 = vf / (z1 + zf);
    } else if (type == FaultType::SLG) {
        i1 = vf / (z0 + z1 + z2 + 3.0 * zf);
        i0 = i1;
        i2 = i1;
    } else if (type == FaultType::LL) {
        i1 = vf / (z1 + z2 + zf);
        i2 = -i1;
        i0 = std::complex<double>(0.0, 0.0);
    } else { // DLG
        const std::complex<double> z0f = z0 + 3.0 * zf;
        const std::complex<double> z_par = (z2 * z0f) / (z2 + z0f);
        i1 = vf / (z1 + z_par);
        i2 = -i1 * (z0f / (z2 + z0f));
        i0 = -i1 * (z2 / (z2 + z0f));
    }

    r.I_seq_pu = {i0, i1, i2};
    r.I_abc_pu = seq_to_abc(r.I_seq_pu);

    const std::complex<double> v0 = -z0 * i0;
    const std::complex<double> v1 = vf - z1 * i1;
    const std::complex<double> v2 = -z2 * i2;
    r.V_seq_pu = {v0, v1, v2};
    r.V_abc_pu = seq_to_abc(r.V_seq_pu);

    r.max_phase_i_pu = std::max({std::abs(r.I_abc_pu[0]),
                                 std::abs(r.I_abc_pu[1]),
                                 std::abs(r.I_abc_pu[2])});
    const double i_base_ka = base_mva / (std::sqrt(3.0) * nominal_kv);
    r.max_phase_i_ka = r.max_phase_i_pu * i_base_ka;
    r.fault_mva = r.max_phase_i_pu * base_mva;
    return r;
}

inline ShortCircuitOracleReport verify_short_circuit(const ShortCircuitProblem& prob,
                                                     const ShortCircuitSolution& sol) {
    ShortCircuitOracleReport rep;
    const int n = static_cast<int>(prob.grid.buses.size());
    if (n <= 0 || sol.num_buses != n || prob.nominal_kv <= 0.0 || prob.c_factor <= 0.0) {
        return rep;
    }
    const size_t n2 = static_cast<size_t>(n) * n;
    if (sol.Z0_dense.size() != n2 || sol.Z1_dense.size() != n2 || sol.Z2_dense.size() != n2) {
        return rep;
    }
    if (static_cast<int>(sol.faults.size()) != n * 4 ||
        static_cast<int>(sol.breakers.size()) != n ||
        static_cast<int>(prob.breaker_rating_ka.size()) != n) {
        return rep;
    }

    auto complex_finite = [](const std::complex<double>& z) {
        return std::isfinite(z.real()) && std::isfinite(z.imag());
    };
    for (size_t k = 0; k < n2; ++k) {
        if (!complex_finite(sol.Z0_dense[k]) ||
            !complex_finite(sol.Z1_dense[k]) ||
            !complex_finite(sol.Z2_dense[k])) {
            return rep;
        }
    }
    for (const auto& f : sol.faults) {
        for (int p = 0; p < 3; ++p) {
            if (!complex_finite(f.I_seq_pu[p]) || !complex_finite(f.I_abc_pu[p]) ||
                !complex_finite(f.V_seq_pu[p]) || !complex_finite(f.V_abc_pu[p])) {
                return rep;
            }
        }
        if (!std::isfinite(f.max_phase_i_pu) || !std::isfinite(f.max_phase_i_ka) ||
            !std::isfinite(f.fault_mva)) {
            return rep;
        }
    }
    for (const auto& bk : sol.breakers) {
        if (!std::isfinite(bk.max_fault_ka) || !std::isfinite(bk.breaker_rating_ka) ||
            !std::isfinite(bk.duty_pct) || !std::isfinite(bk.margin_ka) ||
            bk.breaker_rating_ka <= 0.0) {
            return rep;
        }
    }
    rep.valid_finite = true;

    // 1. Independently build Y_bus^(0,1,2) and verify Y * Z = I to < 1e-12
    std::vector<std::complex<double>> Y0, Y1, Y2;
    build_sequence_ybus(prob, 0, Y0);
    build_sequence_ybus(prob, 1, Y1);
    build_sequence_ybus(prob, 2, Y2);

    rep.z0_inv_err = matrix_inverse_err_inf(n, Y0, sol.Z0_dense);
    rep.z1_inv_err = matrix_inverse_err_inf(n, Y1, sol.Z1_dense);
    rep.z2_inv_err = matrix_inverse_err_inf(n, Y2, sol.Z2_dense);
    rep.max_zbus_inv_err = std::max({rep.z0_inv_err, rep.z1_inv_err, rep.z2_inv_err});
    rep.zbus_inverse_ok = (rep.max_zbus_inv_err < 1e-12);

    // 2. Independently verify all 4 fault types at every bus
    const std::complex<double> vf(prob.c_factor, 0.0);
    const bool is_bolted = (std::abs(prob.z_fault_pu) < 1e-14);

    double max_si = 0.0;
    double max_ai = 0.0;
    double max_av = 0.0;
    double max_bolt = 0.0;
    int passed = 0;

    std::vector<double> bus_max_ka(n, 0.0);
    std::vector<FaultType> bus_gov_type(n, FaultType::THREE_PHASE);
    std::vector<uint8_t> seen(static_cast<size_t>(n) * 4, 0);

    for (const auto& f : sol.faults) {
        if (f.bus < 0 || f.bus >= n) return rep;
        const int t_int = static_cast<int>(f.type);
        if (t_int < 0 || t_int >= 4) return rep;
        const size_t key = static_cast<size_t>(f.bus) * 4 + static_cast<size_t>(t_int);
        if (seen[key]) return rep; // Duplicate fault entry rejected
        seen[key] = 1;

        const size_t diag = static_cast<size_t>(f.bus) * n + static_cast<size_t>(f.bus);
        const auto ref = compute_exact_bus_fault(
            f.bus, f.type, vf,
            sol.Z0_dense[diag], sol.Z1_dense[diag], sol.Z2_dense[diag],
            prob.z_fault_pu, prob.grid.base_mva, prob.nominal_kv);

        double local_si = 0.0;
        double local_ai = 0.0;
        double local_av = 0.0;
        for (int p = 0; p < 3; ++p) {
            local_si = std::max(local_si, std::abs(f.I_seq_pu[p] - ref.I_seq_pu[p]));
            local_ai = std::max(local_ai, std::abs(f.I_abc_pu[p] - ref.I_abc_pu[p]));
            local_av = std::max(local_av, std::abs(f.V_abc_pu[p] - ref.V_abc_pu[p]));
        }
        local_ai = std::max(local_ai, std::abs(f.max_phase_i_pu - ref.max_phase_i_pu));
        max_si = std::max(max_si, local_si);
        max_ai = std::max(max_ai, local_ai);
        max_av = std::max(max_av, local_av);

        double local_bolt = 0.0;
        if (is_bolted) {
            if (f.type == FaultType::THREE_PHASE) {
                local_bolt = std::max({std::abs(f.V_abc_pu[0]),
                                       std::abs(f.V_abc_pu[1]),
                                       std::abs(f.V_abc_pu[2])});
            } else if (f.type == FaultType::SLG) {
                local_bolt = std::max({std::abs(f.V_abc_pu[0]),
                                       std::abs(f.I_abc_pu[1]),
                                       std::abs(f.I_abc_pu[2])});
            } else if (f.type == FaultType::LL) {
                local_bolt = std::max(std::abs(f.V_abc_pu[1] - f.V_abc_pu[2]),
                                      std::abs(f.I_abc_pu[0]));
            } else { // DLG
                local_bolt = std::max({std::abs(f.V_abc_pu[1]),
                                       std::abs(f.V_abc_pu[2]),
                                       std::abs(f.I_abc_pu[0])});
            }
            max_bolt = std::max(max_bolt, local_bolt);
        }

        const bool ka_ok = std::abs(f.max_phase_i_ka - ref.max_phase_i_ka) < 1e-9;
        if (local_si < 1e-11 && local_ai < 1e-11 && local_av < 1e-11 &&
            local_bolt < 1e-11 && ka_ok) {
            passed++;
        }

        if (ref.max_phase_i_ka > bus_max_ka[f.bus]) {
            bus_max_ka[f.bus] = ref.max_phase_i_ka;
            bus_gov_type[f.bus] = f.type;
        }
    }

    rep.total_faults_checked = n * 4;
    rep.faults_passed = passed;
    rep.max_seq_i_err_pu = max_si;
    rep.max_abc_i_err_pu = max_ai;
    rep.max_abc_v_err_pu = max_av;
    rep.max_bolted_boundary_err_pu = max_bolt;
    rep.fault_currents_ok = (max_si < 1e-11) && (max_ai < 1e-11);
    rep.phase_voltages_ok = (max_av < 1e-11);
    rep.bolted_boundary_ok = (max_bolt < 1e-11);

    // 3. Independently verify circuit-breaker interrupting-rating margins
    double max_bk_err = 0.0;
    int bk_viol = 0;
    double sys_max_ka = 0.0;
    int worst_bus = -1;
    FaultType worst_type = FaultType::THREE_PHASE;
    double max_duty = 0.0;
    double min_margin = std::numeric_limits<double>::infinity();
    bool rating_match_ok = true;

    for (int i = 0; i < n; ++i) {
        const auto& bk = sol.breakers[i];
        if (bk.bus != i) {
            rating_match_ok = false;
            break;
        }
        const double rating = prob.breaker_rating_ka[i];
        const double ref_ka = bus_max_ka[i];
        const double ref_duty = 100.0 * ref_ka / rating;
        const double ref_margin = rating - ref_ka;
        const bool ref_adeq = (ref_ka <= rating + 1e-9);

        max_bk_err = std::max(max_bk_err, std::abs(bk.max_fault_ka - ref_ka));
        max_bk_err = std::max(max_bk_err, std::abs(bk.breaker_rating_ka - rating));
        max_bk_err = std::max(max_bk_err, std::abs(bk.margin_ka - ref_margin));
        if (std::abs(bk.duty_pct - ref_duty) > 1e-7 || bk.adequate != ref_adeq) {
            rating_match_ok = false;
        }
        if (!ref_adeq) bk_viol++;

        if (ref_ka > sys_max_ka) {
            sys_max_ka = ref_ka;
            worst_bus = i;
            worst_type = bus_gov_type[i];
        }
        max_duty = std::max(max_duty, ref_duty);
        min_margin = std::min(min_margin, ref_margin);
    }

    rep.max_breaker_ka_err = max_bk_err;
    rep.breaker_violations = bk_viol;
    rep.system_max_fault_ka = sys_max_ka;
    rep.worst_fault_bus = worst_bus;
    rep.worst_fault_type = worst_type;
    rep.max_breaker_duty_pct = max_duty;
    rep.min_breaker_margin_ka = min_margin;
    rep.breaker_ratings_ok = rating_match_ok && (max_bk_err < 1e-9);
    rep.all_breakers_adequate = (bk_viol == 0);

    rep.all_ok = rep.valid_finite && rep.zbus_inverse_ok && rep.fault_currents_ok &&
                 rep.phase_voltages_ok && rep.bolted_boundary_ok &&
                 rep.breaker_ratings_ok && rep.all_breakers_adequate &&
                 (rep.faults_passed == rep.total_faults_checked);
    return rep;
}

} // namespace oracle_v10
} // namespace northstar
