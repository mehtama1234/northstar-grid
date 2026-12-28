#pragma once

// ============================================================================
// NorthStar-Grid v2.0.0 — v4_transient_stability.hpp
// Classical Multi-Machine Transient Rotor-Angle Stability Simulator
//   - Exact Kron-reduced pre-fault, 3-phase-fault, and post-fault Y_red
//   - Classical swing equation:
//       M_i * d^2(delta_i)/dt^2 + D_i * d(delta_i)/dt = P_m,i - P_e,i(delta)
//   - 4th-Order Runge-Kutta (RK4) integrator with exact fault-clearing hit
//   - Pre-fault equilibrium verification (max |P_m - P_e(delta_0)| < 1e-12)
//   - Exact Critical Clearing Time (CCT) bisection & separatrix (< 180 deg)
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"
#include "v1_sparse_nr.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace northstar {
namespace solvers {

struct MachineParam {
    int gen_idx = 0;
    int bus_idx = 0;
    double H_sec = 4.0;      // Inertia constant (s)
    double M = 0.0;          // 2*H / omega_s (p.u. * s^2 / rad)
    double D = 0.015;        // Damping coefficient (p.u. * s / rad)
    double xd_prime = 0.12;  // Transient reactance (p.u. on system base)
    double E_mag = 1.0;      // Constant internal EMF magnitude |E'| (p.u.)
    double delta0 = 0.0;     // Pre-fault equilibrium rotor angle (rad)
    double Pm_pu = 0.0;      // Mechanical power input (p.u.)
};

struct ComplexMatrix {
    int rows = 0;
    int cols = 0;
    std::vector<std::complex<double>> data;

    ComplexMatrix() = default;
    ComplexMatrix(int r, int c)
        : rows(r), cols(c), data(static_cast<size_t>(r) * static_cast<size_t>(c), {0.0, 0.0}) {}

    std::complex<double>& operator()(int r, int c) {
        return data[static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)];
    }
    const std::complex<double>& operator()(int r, int c) const {
        return data[static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)];
    }
};

struct TrajectoryPoint {
    double t_sec = 0.0;
    double max_spread_deg = 0.0;
    std::vector<double> delta_deg; // relative to COI or generator 0
};

struct TransientSimResult {
    double t_clear_sec = 0.0;
    double dt_sec = 0.002;
    double t_end_sec = 2.0;
    bool stable = false;
    double max_angle_spread_deg = 0.0;
    std::vector<double> final_delta_rad;
    std::vector<double> final_omega_rad_s;
    std::vector<TrajectoryPoint> trace;
};

struct TransientCaseConfig {
    int fault_bus = 0;       // 0-based bus where bolted 3-phase fault occurs
    int cleared_branch = 0;  // 0-based branch tripped to clear the fault
    double freq_hz = 60.0;
    double dt_sec = 0.002;
    double t_end_sec = 2.0;
    double damping_d = 0.015;
    double separatrix_deg = 180.0;
};

struct TransientStudyResult {
    std::string grid_name;
    int num_machines = 0;
    int fault_bus = 0;
    int cleared_branch = 0;
    double prefault_power_mismatch_pu = 0.0;
    bool prefault_equilibrium_ok = false;

    double cct_sec = 0.0;
    double stable_test_t_clear_sec = 0.0;
    double unstable_test_t_clear_sec = 0.0;
    TransientSimResult stable_sim;
    TransientSimResult unstable_sim;
    bool separatrix_verified = false;
};

namespace transient_detail {

constexpr double kPi = 3.14159265358979323846;

// Solve A * X = B for complex dense matrices (A is n x n, B is n x m)
inline bool solve_complex_multi_rhs(ComplexMatrix A, ComplexMatrix B, ComplexMatrix& X) {
    const int n = A.rows;
    const int m = B.cols;
    X = ComplexMatrix(n, m);

    for (int k = 0; k < n; ++k) {
        int piv = k;
        double max_abs = std::abs(A(k, k));
        for (int i = k + 1; i < n; ++i) {
            double v = std::abs(A(i, k));
            if (v > max_abs) {
                max_abs = v;
                piv = i;
            }
        }
        if (max_abs < 1e-15 || !std::isfinite(max_abs)) return false;
        if (piv != k) {
            for (int j = k; j < n; ++j) std::swap(A(k, j), A(piv, j));
            for (int j = 0; j < m; ++j) std::swap(B(k, j), B(piv, j));
        }
        const std::complex<double> inv_diag = std::complex<double>(1.0, 0.0) / A(k, k);
        for (int i = k + 1; i < n; ++i) {
            const std::complex<double> f = A(i, k) * inv_diag;
            if (f == std::complex<double>(0.0, 0.0)) continue;
            A(i, k) = {0.0, 0.0};
            for (int j = k + 1; j < n; ++j) A(i, j) -= f * A(k, j);
            for (int j = 0; j < m; ++j) B(i, j) -= f * B(k, j);
        }
    }

    for (int i = n - 1; i >= 0; --i) {
        const std::complex<double> inv_diag = std::complex<double>(1.0, 0.0) / A(i, i);
        for (int j = 0; j < m; ++j) {
            std::complex<double> sum = B(i, j);
            for (int k = i + 1; k < n; ++k) sum -= A(i, k) * X(k, j);
            X(i, j) = sum * inv_diag;
            if (!std::isfinite(X(i, j).real()) || !std::isfinite(X(i, j).imag())) return false;
        }
    }
    return true;
}

// Build exact Kron-reduced admittance matrix Y_red (m x m)
// If bolted_fault_bus >= 0, that bus is shorted to ground (V = 0 -> eliminated from Y_bb)
inline bool build_kron_yred(const Grid& grid,
                            const PowerFlowSolution& pf_sol,
                            const std::vector<MachineParam>& machines,
                            int bolted_fault_bus,
                            ComplexMatrix& Y_red) {
    const int n = static_cast<int>(grid.buses.size());
    const int m = static_cast<int>(machines.size());

    std::vector<double> G, B;
    oracle::build_ybus_dense(grid, G, B);

    // Map active non-faulted buses to reduced indices 0..nb-1
    std::vector<int> bus_map(n, -1);
    int nb = 0;
    for (int i = 0; i < n; ++i) {
        if (i == bolted_fault_bus) continue;
        bus_map[i] = nb++;
    }

    ComplexMatrix Ygg(m, m);
    ComplexMatrix Ygb(m, nb);
    ComplexMatrix Ybg(nb, m);
    ComplexMatrix Ybb(nb, nb);

    // Populate Ybb from dense Y_bus + constant-impedance equivalent loads
    for (int i = 0; i < n; ++i) {
        int ri = bus_map[i];
        if (ri < 0) continue;
        for (int j = 0; j < n; ++j) {
            int cj = bus_map[j];
            if (cj < 0) continue;
            Ybb(ri, cj) = std::complex<double>(G[static_cast<size_t>(i) * n + j],
                                               B[static_cast<size_t>(i) * n + j]);
        }
        // Constant-impedance load equivalent: y_L = (Pd - j Qd) / (base_mva * |V|^2)
        const double v2 = pf_sol.V[i] * pf_sol.V[i];
        const std::complex<double> y_load(grid.buses[i].pd_mw / (grid.base_mva * v2),
                                          -grid.buses[i].qd_mvar / (grid.base_mva * v2));
        Ybb(ri, ri) += y_load;
    }

    // Augment with generator transient reactances y'_d = 1 / (j x'_d)
    for (int g = 0; g < m; ++g) {
        const std::complex<double> yd(0.0, -1.0 / machines[g].xd_prime);
        Ygg(g, g) += yd;
        const int b = machines[g].bus_idx;
        const int rb = bus_map[b];
        if (rb >= 0) {
            Ygb(g, rb) -= yd;
            Ybg(rb, g) -= yd;
            Ybb(rb, rb) += yd;
        }
    }

    // Solve Ybb * X = Ybg, then Y_red = Ygg - Ygb * X
    ComplexMatrix X;
    if (!solve_complex_multi_rhs(Ybb, Ybg, X)) return false;

    Y_red = Ygg;
    for (int i = 0; i < m; ++i) {
        for (int j = 0; j < m; ++j) {
            std::complex<double> acc(0.0, 0.0);
            for (int k = 0; k < nb; ++k) {
                acc += Ygb(i, k) * X(k, j);
            }
            Y_red(i, j) -= acc;
        }
    }
    return true;
}

// Compute electrical active power P_e,i(delta) for all machines
inline void compute_pe(const std::vector<MachineParam>& machines,
                       const ComplexMatrix& Y_red,
                       const std::vector<double>& delta,
                       std::vector<double>& Pe) {
    const int m = static_cast<int>(machines.size());
    Pe.resize(m);
    for (int i = 0; i < m; ++i) {
        const double Ei = machines[i].E_mag;
        const double di = delta[i];
        double pi = Ei * Ei * Y_red(i, i).real();
        for (int j = 0; j < m; ++j) {
            if (j == i) continue;
            const double dt = di - delta[j];
            const std::complex<double> yij = Y_red(i, j);
            pi += Ei * machines[j].E_mag * (yij.real() * std::cos(dt) + yij.imag() * std::sin(dt));
        }
        Pe[i] = pi;
    }
}

inline void swing_rhs(const std::vector<MachineParam>& machines,
                      const ComplexMatrix& Y_red,
                      const std::vector<double>& delta,
                      const std::vector<double>& omega,
                      std::vector<double>& d_delta,
                      std::vector<double>& d_omega,
                      std::vector<double>& pe_buf) {
    const int m = static_cast<int>(machines.size());
    compute_pe(machines, Y_red, delta, pe_buf);
    d_delta.resize(m);
    d_omega.resize(m);
    for (int i = 0; i < m; ++i) {
        d_delta[i] = omega[i];
        d_omega[i] = (machines[i].Pm_pu - pe_buf[i] - machines[i].D * omega[i]) / machines[i].M;
    }
}

inline void rk4_step(const std::vector<MachineParam>& machines,
                     const ComplexMatrix& Y_red,
                     double dt,
                     std::vector<double>& delta,
                     std::vector<double>& omega) {
    const int m = static_cast<int>(machines.size());
    std::vector<double> k1d(m), k1w(m), k2d(m), k2w(m), k3d(m), k3w(m), k4d(m), k4w(m);
    std::vector<double> td(m), tw(m), pe_buf(m);

    swing_rhs(machines, Y_red, delta, omega, k1d, k1w, pe_buf);

    for (int i = 0; i < m; ++i) {
        td[i] = delta[i] + 0.5 * dt * k1d[i];
        tw[i] = omega[i] + 0.5 * dt * k1w[i];
    }
    swing_rhs(machines, Y_red, td, tw, k2d, k2w, pe_buf);

    for (int i = 0; i < m; ++i) {
        td[i] = delta[i] + 0.5 * dt * k2d[i];
        tw[i] = omega[i] + 0.5 * dt * k2w[i];
    }
    swing_rhs(machines, Y_red, td, tw, k3d, k3w, pe_buf);

    for (int i = 0; i < m; ++i) {
        td[i] = delta[i] + dt * k3d[i];
        tw[i] = omega[i] + dt * k3w[i];
    }
    swing_rhs(machines, Y_red, td, tw, k4d, k4w, pe_buf);

    const double h6 = dt / 6.0;
    for (int i = 0; i < m; ++i) {
        delta[i] += h6 * (k1d[i] + 2.0 * k2d[i] + 2.0 * k3d[i] + k4d[i]);
        omega[i] += h6 * (k1w[i] + 2.0 * k2w[i] + 2.0 * k3w[i] + k4w[i]);
    }
}

inline double angle_spread_deg(const std::vector<double>& delta) {
    if (delta.empty()) return 0.0;
    double mn = delta[0], mx = delta[0];
    for (double d : delta) {
        if (!std::isfinite(d)) return 1e9;
        mn = std::min(mn, d);
        mx = std::max(mx, d);
    }
    return (mx - mn) * (180.0 / kPi);
}

} // namespace transient_detail

struct TransientModel {
    std::vector<MachineParam> machines;
    ComplexMatrix Y_pre;
    ComplexMatrix Y_fault;
    ComplexMatrix Y_post;
    double prefault_mismatch_pu = 0.0;
    bool valid = false;
};

inline TransientModel build_transient_model(const Grid& grid,
                                            const PowerFlowSolution& pf_sol,
                                            const OracleReport& pf_rep,
                                            const TransientCaseConfig& cfg) {
    TransientModel model;
    const double omega_s = 2.0 * transient_detail::kPi * cfg.freq_hz;
    const int ng = static_cast<int>(grid.gens.size());

    for (int g = 0; g < ng; ++g) {
        if (!grid.gens[g].in_service) continue;
        MachineParam mp;
        mp.gen_idx = g;
        mp.bus_idx = grid.gens[g].bus;
        // Realistic inertia H (s) and transient reactance x'_d scaled by unit rating
        mp.H_sec = 2.5 + 0.012 * grid.gens[g].p_max;
        mp.M = 2.0 * mp.H_sec / omega_s;
        mp.D = cfg.damping_d;
        mp.xd_prime = 0.18 * (100.0 / std::max(grid.gens[g].p_max, 60.0));

        const double pg_pu = pf_rep.resolved_Pg_mw[g] / grid.base_mva;
        const double qg_pu = pf_rep.resolved_Qg_mvar[g] / grid.base_mva;
        const std::complex<double> vb = std::polar(pf_sol.V[mp.bus_idx], pf_sol.theta[mp.bus_idx]);
        const std::complex<double> ig = std::conj(std::complex<double>(pg_pu, qg_pu) / vb);
        const std::complex<double> E = vb + std::complex<double>(0.0, mp.xd_prime) * ig;
        mp.E_mag = std::abs(E);
        mp.delta0 = std::arg(E);
        mp.Pm_pu = pg_pu;
        model.machines.push_back(mp);
    }

    if (model.machines.size() < 2) return model;

    // Pre-fault Y_red
    if (!transient_detail::build_kron_yred(grid, pf_sol, model.machines, -1, model.Y_pre)) {
        return model;
    }
    // Fault-on Y_red (bolted 3-phase fault at cfg.fault_bus)
    if (!transient_detail::build_kron_yred(grid, pf_sol, model.machines, cfg.fault_bus, model.Y_fault)) {
        return model;
    }
    // Post-fault Y_red (fault cleared + cfg.cleared_branch tripped)
    Grid g_post = grid;
    if (cfg.cleared_branch >= 0 && cfg.cleared_branch < static_cast<int>(g_post.branches.size())) {
        g_post.branches[cfg.cleared_branch].in_service = false;
    }
    if (!transient_detail::build_kron_yred(g_post, pf_sol, model.machines, -1, model.Y_post)) {
        return model;
    }

    // Verify exact pre-fault power balance P_m,i == P_e,i(delta_0)
    const int m = static_cast<int>(model.machines.size());
    std::vector<double> delta0(m), pe0(m);
    for (int i = 0; i < m; ++i) delta0[i] = model.machines[i].delta0;
    transient_detail::compute_pe(model.machines, model.Y_pre, delta0, pe0);

    double max_mis = 0.0;
    for (int i = 0; i < m; ++i) {
        max_mis = std::max(max_mis, std::abs(model.machines[i].Pm_pu - pe0[i]));
    }
    model.prefault_mismatch_pu = max_mis;
    model.valid = true;
    return model;
}

inline TransientSimResult simulate_transient_rk4(const TransientModel& model,
                                                 double t_clear_sec,
                                                 double dt_sec = 0.002,
                                                 double t_end_sec = 2.0,
                                                 double separatrix_deg = 180.0,
                                                 bool record_trace = false,
                                                 double trace_stride_sec = 0.02) {
    TransientSimResult res;
    res.t_clear_sec = t_clear_sec;
    res.dt_sec = dt_sec;
    res.t_end_sec = t_end_sec;

    const int m = static_cast<int>(model.machines.size());
    std::vector<double> delta(m), omega(m, 0.0);
    for (int i = 0; i < m; ++i) delta[i] = model.machines[i].delta0;

    double max_spread = transient_detail::angle_spread_deg(delta);
    double next_trace_t = 0.0;

    auto push_trace = [&](double t) {
        if (!record_trace) return;
        TrajectoryPoint pt;
        pt.t_sec = t;
        pt.max_spread_deg = transient_detail::angle_spread_deg(delta);
        // Center-of-inertia (COI) reference angle for clean visualization
        double m_sum = 0.0, d_sum = 0.0;
        for (int i = 0; i < m; ++i) {
            m_sum += model.machines[i].M;
            d_sum += model.machines[i].M * delta[i];
        }
        const double delta_coi = d_sum / m_sum;
        pt.delta_deg.resize(m);
        for (int i = 0; i < m; ++i) {
            pt.delta_deg[i] = (delta[i] - delta_coi) * (180.0 / transient_detail::kPi);
        }
        res.trace.push_back(std::move(pt));
    };

    push_trace(0.0);
    next_trace_t = trace_stride_sec;

    // Phase 1: Fault-on integration [0, t_clear_sec]
    double t = 0.0;
    while (t < t_clear_sec - 1e-12) {
        const double h = std::min(dt_sec, t_clear_sec - t);
        transient_detail::rk4_step(model.machines, model.Y_fault, h, delta, omega);
        t += h;
        max_spread = std::max(max_spread, transient_detail::angle_spread_deg(delta));
        if (record_trace && t >= next_trace_t - 1e-9) {
            push_trace(t);
            next_trace_t += trace_stride_sec;
        }
    }

    // Phase 2: Post-fault integration [t_clear_sec, t_end_sec]
    while (t < t_end_sec - 1e-12) {
        const double h = std::min(dt_sec, t_end_sec - t);
        transient_detail::rk4_step(model.machines, model.Y_post, h, delta, omega);
        t += h;
        max_spread = std::max(max_spread, transient_detail::angle_spread_deg(delta));
        if (record_trace && t >= next_trace_t - 1e-9) {
            push_trace(t);
            next_trace_t += trace_stride_sec;
        }
    }

    res.max_angle_spread_deg = max_spread;
    res.stable = (max_spread < separatrix_deg);
    res.final_delta_rad = delta;
    res.final_omega_rad_s = omega;
    return res;
}

inline TransientStudyResult run_transient_stability_study(const Grid& grid,
                                                          const TransientCaseConfig& cfg) {
    TransientStudyResult out;
    out.grid_name = grid.name;
    out.fault_bus = cfg.fault_bus;
    out.cleared_branch = cfg.cleared_branch;

    // 1. Exact pre-fault AC power flow verified by frozen oracle
    PowerFlowSolution pf_sol = solve_v1_sparse_nr(grid);
    OracleReport pf_rep = oracle::verify(grid, pf_sol);
    if (!pf_rep.all_ok) return out;

    // 2. Build exact Kron-reduced pre/fault/post models
    TransientModel model = build_transient_model(grid, pf_sol, pf_rep, cfg);
    if (!model.valid) return out;

    out.num_machines = static_cast<int>(model.machines.size());
    out.prefault_power_mismatch_pu = model.prefault_mismatch_pu;
    out.prefault_equilibrium_ok = (model.prefault_mismatch_pu < 1e-12);

    // 3. Bracket CCT [t_lo (stable), t_hi (unstable)]
    double t_lo = 0.0;
    double t_hi = 0.05;
    while (t_hi < 1.5) {
        auto sim = simulate_transient_rk4(model, t_hi, cfg.dt_sec, cfg.t_end_sec, cfg.separatrix_deg, false);
        if (!sim.stable) break;
        t_lo = t_hi;
        t_hi *= 2.0;
    }

    // 4. Exact bisection for Critical Clearing Time (22 iterations -> < 1e-4 s precision)
    for (int iter = 0; iter < 22; ++iter) {
        const double mid = 0.5 * (t_lo + t_hi);
        auto sim = simulate_transient_rk4(model, mid, cfg.dt_sec, cfg.t_end_sec, cfg.separatrix_deg, false);
        if (sim.stable) {
            t_lo = mid;
        } else {
            t_hi = mid;
        }
    }
    out.cct_sec = 0.5 * (t_lo + t_hi);

    // 5. Verify stable (< CCT) vs unstable (> CCT) trajectories with full trace
    out.stable_test_t_clear_sec = std::max(0.01, out.cct_sec - 0.015);
    out.unstable_test_t_clear_sec = out.cct_sec + 0.020;
    out.stable_sim = simulate_transient_rk4(model, out.stable_test_t_clear_sec,
                                            cfg.dt_sec, cfg.t_end_sec, cfg.separatrix_deg, true, 0.02);
    out.unstable_sim = simulate_transient_rk4(model, out.unstable_test_t_clear_sec,
                                              cfg.dt_sec, cfg.t_end_sec, cfg.separatrix_deg, true, 0.02);
    out.separatrix_verified = out.prefault_equilibrium_ok &&
                              out.stable_sim.stable &&
                              !out.unstable_sim.stable;
    return out;
}

} // namespace solvers
} // namespace northstar
