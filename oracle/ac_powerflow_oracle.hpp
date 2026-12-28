#pragma once

// ============================================================================
// NorthStar-Grid v1.0.0 — Frozen External Physics Oracle (No Self-Grading)
// Exact FP64 Nonlinear AC Power Flow Kirchhoff Residual & Security Verifier.
// SHA-256 locked in oracle/ORACLE.sha256. Zero external dependencies.
// ============================================================================

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace northstar {

enum class BusType : int {
    PQ = 1,
    PV = 2,
    SLACK = 3
};

struct Bus {
    int id = 0;           // 0-based index
    BusType type = BusType::PQ;
    double pd_mw = 0.0;   // Active load (MW)
    double qd_mvar = 0.0; // Reactive load (MVAr)
    double gs_mw = 0.0;   // Shunt conductance (MW at V=1.0 p.u.)
    double bs_mvar = 0.0; // Shunt susceptance (MVAr at V=1.0 p.u.)
    double v_init = 1.0;  // Initial / setpoint voltage magnitude (p.u.)
    double va_init = 0.0; // Initial voltage angle (rad)
    double v_min = 0.95;  // Lower voltage bound (p.u.)
    double v_max = 1.05;  // Upper voltage bound (p.u.)
};

struct Branch {
    int from = 0;          // 0-based from bus
    int to = 0;            // 0-based to bus
    double r = 0.0;        // Series resistance (p.u.)
    double x = 0.01;       // Series reactance (p.u.)
    double b = 0.0;        // Total line charging susceptance (p.u.)
    double rate_a_mva = 0.0; // Thermal MVA limit (0 => unconstrained)
    double tap = 1.0;      // Off-nominal tap ratio (0 or 1 => nominal)
    double shift_rad = 0.0;// Phase shift angle (rad)
    bool in_service = true;
};

struct Generator {
    int bus = 0;          // 0-based bus index
    double pg_mw = 0.0;   // Scheduled active power (MW)
    double qg_mvar = 0.0; // Initial/computed reactive power (MVAr)
    double q_max = 100.0; // Max reactive power (MVAr)
    double q_min = -100.0;// Min reactive power (MVAr)
    double vg_pu = 1.0;   // Voltage magnitude setpoint (p.u.)
    double p_max = 100.0; // Max active power (MW)
    double p_min = 0.0;   // Min active power (MW)
    double c2 = 0.01;     // Quadratic cost ($ / MW^2-hr)
    double c1 = 20.0;     // Linear cost ($ / MW-hr)
    double c0 = 0.0;      // Fixed cost ($ / hr)
    bool in_service = true;
};

struct Grid {
    std::string name;
    double base_mva = 100.0;
    std::vector<Bus> buses;
    std::vector<Branch> branches;
    std::vector<Generator> gens;
};

struct PowerFlowSolution {
    std::vector<double> V;       // Bus voltage magnitudes (p.u.)
    std::vector<double> theta;   // Bus voltage angles (rad)
    std::vector<double> Pg_mw;   // Optional generator active outputs (MW), size == gens.size()
    std::vector<double> Qg_mvar; // Optional generator reactive outputs (MVAr), size == gens.size()
    bool converged = false;
    int iterations = 0;
};

struct OracleOptions {
    double mismatch_tol_pu = 1e-8;
    double v_tol_pu = 1e-6;
    double gen_tol_mw = 1e-4;
    double thermal_tol_mva = 1e-4;
    bool enforce_voltage_bounds = true;
    bool enforce_gen_bounds = true;
    bool enforce_thermal_limits = true;
    bool check_explicit_gen_dispatch = false;
};

struct OracleReport {
    bool valid_finite = false;
    bool kirchhoff_ok = false;
    bool voltage_ok = false;
    bool gen_bounds_ok = false;
    bool thermal_ok = false;
    bool all_ok = false;

    double max_p_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_q_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_mismatch_pu = std::numeric_limits<double>::infinity();

    double min_v_pu = std::numeric_limits<double>::infinity();
    double max_v_pu = 0.0;
    int worst_v_bus = -1;
    int voltage_violations = 0;

    int gen_p_violations = 0;
    int gen_q_violations = 0;

    double max_line_loading_pct = 0.0;
    int worst_line_idx = -1;
    int thermal_violations = 0;

    double total_gen_mw = 0.0;
    double total_load_mw = 0.0;
    double total_loss_mw = 0.0;
    double total_cost_per_hr = 0.0;

    std::vector<double> P_calc_pu;
    std::vector<double> Q_calc_pu;
    std::vector<double> line_s_mva;
    std::vector<double> resolved_Pg_mw;
    std::vector<double> resolved_Qg_mvar;
};

namespace oracle {

inline void build_ybus_dense(const Grid& grid,
                             std::vector<double>& G,
                             std::vector<double>& B) {
    const int n = static_cast<int>(grid.buses.size());
    G.assign(static_cast<size_t>(n) * static_cast<size_t>(n), 0.0);
    B.assign(static_cast<size_t>(n) * static_cast<size_t>(n), 0.0);

    // Bus shunts
    for (int i = 0; i < n; ++i) {
        G[static_cast<size_t>(i) * n + i] += grid.buses[i].gs_mw / grid.base_mva;
        B[static_cast<size_t>(i) * n + i] += grid.buses[i].bs_mvar / grid.base_mva;
    }

    // Branches
    for (const auto& br : grid.branches) {
        if (!br.in_service) continue;
        const int f = br.from;
        const int t = br.to;
        if (f < 0 || f >= n || t < 0 || t >= n) continue;

        const std::complex<double> z(br.r, br.x);
        const std::complex<double> ys = std::complex<double>(1.0, 0.0) / z;
        const std::complex<double> ysh(0.0, 0.5 * br.b);

        const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
        const std::complex<double> a =
            std::polar(tap_mag, br.shift_rad);
        const double a2 = tap_mag * tap_mag;

        const std::complex<double> yff = (ys + ysh) / a2;
        const std::complex<double> yft = -ys / std::conj(a);
        const std::complex<double> ytf = -ys / a;
        const std::complex<double> ytt = ys + ysh;

        G[static_cast<size_t>(f) * n + f] += yff.real();
        B[static_cast<size_t>(f) * n + f] += yff.imag();
        G[static_cast<size_t>(f) * n + t] += yft.real();
        B[static_cast<size_t>(f) * n + t] += yft.imag();
        G[static_cast<size_t>(t) * n + f] += ytf.real();
        B[static_cast<size_t>(t) * n + f] += ytf.imag();
        G[static_cast<size_t>(t) * n + t] += ytt.real();
        B[static_cast<size_t>(t) * n + t] += ytt.imag();
    }
}

inline OracleReport verify(const Grid& grid,
                           const PowerFlowSolution& sol,
                           const OracleOptions& opts = OracleOptions{}) {
    OracleReport rep;
    const int n = static_cast<int>(grid.buses.size());
    const int ng = static_cast<int>(grid.gens.size());
    const int nl = static_cast<int>(grid.branches.size());

    if (n == 0 || static_cast<int>(sol.V.size()) != n ||
        static_cast<int>(sol.theta.size()) != n) {
        return rep;
    }

    // 1. Finite check on all inputs
    for (int i = 0; i < n; ++i) {
        if (!std::isfinite(sol.V[i]) || !std::isfinite(sol.theta[i]) || sol.V[i] <= 0.0) {
            return rep;
        }
    }
    const bool has_pg = (static_cast<int>(sol.Pg_mw.size()) == ng);
    const bool has_qg = (static_cast<int>(sol.Qg_mvar.size()) == ng);
    if (has_pg) {
        for (int g = 0; g < ng; ++g) {
            if (!std::isfinite(sol.Pg_mw[g])) return rep;
        }
    }
    if (has_qg) {
        for (int g = 0; g < ng; ++g) {
            if (!std::isfinite(sol.Qg_mvar[g])) return rep;
        }
    }
    rep.valid_finite = true;

    // 2. Build exact dense Y_bus independently of any solver
    std::vector<double> G, B;
    build_ybus_dense(grid, G, B);

    // 3. Exact FP64 nonlinear AC power injections P_calc, Q_calc
    rep.P_calc_pu.assign(n, 0.0);
    rep.Q_calc_pu.assign(n, 0.0);
    for (int i = 0; i < n; ++i) {
        double pi = 0.0;
        double qi = 0.0;
        const double vi = sol.V[i];
        const double ti = sol.theta[i];
        const size_t row = static_cast<size_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            const double gij = G[row + j];
            const double bij = B[row + j];
            if (gij == 0.0 && bij == 0.0) continue;
            const double dt = ti - sol.theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vivj = vi * sol.V[j];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }
        rep.P_calc_pu[i] = pi;
        rep.Q_calc_pu[i] = qi;
    }

    // 4. Specified net injections per bus from generators and loads
    std::vector<double> Pg_bus_mw(n, 0.0);
    std::vector<double> Qg_bus_mvar(n, 0.0);
    std::vector<std::vector<int>> bus_gens(n);
    rep.resolved_Pg_mw.assign(ng, 0.0);
    rep.resolved_Qg_mvar.assign(ng, 0.0);

    for (int g = 0; g < ng; ++g) {
        if (!grid.gens[g].in_service) continue;
        const double pg = has_pg ? sol.Pg_mw[g] : grid.gens[g].pg_mw;
        const double qg = has_qg ? sol.Qg_mvar[g] : grid.gens[g].qg_mvar;
        rep.resolved_Pg_mw[g] = pg;
        rep.resolved_Qg_mvar[g] = qg;
        const int b = grid.gens[g].bus;
        if (b >= 0 && b < n) {
            Pg_bus_mw[b] += pg;
            Qg_bus_mvar[b] += qg;
            bus_gens[b].push_back(g);
        }
    }

    // 5. Kirchhoff mismatch check & slack/PV reactive/active recovery
    double max_dp = 0.0;
    double max_dq = 0.0;
    for (int i = 0; i < n; ++i) {
        const auto& bus = grid.buses[i];
        const double p_spec = (Pg_bus_mw[i] - bus.pd_mw) / grid.base_mva;
        const double q_spec = (Qg_bus_mvar[i] - bus.qd_mvar) / grid.base_mva;
        const double dp = std::abs(p_spec - rep.P_calc_pu[i]);
        const double dq = std::abs(q_spec - rep.Q_calc_pu[i]);

        if (bus.type == BusType::PQ) {
            max_dp = std::max(max_dp, dp);
            max_dq = std::max(max_dq, dq);
        } else if (bus.type == BusType::PV) {
            max_dp = std::max(max_dp, dp);
            if (opts.check_explicit_gen_dispatch && has_qg) {
                max_dq = std::max(max_dq, dq);
            } else if (!bus_gens[i].empty()) {
                // Recover reactive output from Kirchhoff balance
                const double q_need = rep.Q_calc_pu[i] * grid.base_mva + bus.qd_mvar;
                const double share = q_need / static_cast<double>(bus_gens[i].size());
                for (int g : bus_gens[i]) rep.resolved_Qg_mvar[g] = share;
            }
        } else { // SLACK
            if (opts.check_explicit_gen_dispatch && has_pg) {
                max_dp = std::max(max_dp, dp);
            } else if (!bus_gens[i].empty()) {
                const double p_need = rep.P_calc_pu[i] * grid.base_mva + bus.pd_mw;
                const double share = p_need / static_cast<double>(bus_gens[i].size());
                for (int g : bus_gens[i]) rep.resolved_Pg_mw[g] = share;
            }
            if (opts.check_explicit_gen_dispatch && has_qg) {
                max_dq = std::max(max_dq, dq);
            } else if (!bus_gens[i].empty()) {
                const double q_need = rep.Q_calc_pu[i] * grid.base_mva + bus.qd_mvar;
                const double share = q_need / static_cast<double>(bus_gens[i].size());
                for (int g : bus_gens[i]) rep.resolved_Qg_mvar[g] = share;
            }
        }
    }

    rep.max_p_mismatch_pu = max_dp;
    rep.max_q_mismatch_pu = max_dq;
    rep.max_mismatch_pu = std::max(max_dp, max_dq);
    rep.kirchhoff_ok = (rep.max_mismatch_pu < opts.mismatch_tol_pu);

    // 6. Bus voltage bounds check [v_min, v_max] (default [0.95, 1.05])
    rep.min_v_pu = std::numeric_limits<double>::infinity();
    rep.max_v_pu = 0.0;
    rep.voltage_violations = 0;
    double worst_v_margin = 0.0;
    for (int i = 0; i < n; ++i) {
        const double v = sol.V[i];
        if (v < rep.min_v_pu) rep.min_v_pu = v;
        if (v > rep.max_v_pu) rep.max_v_pu = v;
        const double low_viol = grid.buses[i].v_min - v;
        const double high_viol = v - grid.buses[i].v_max;
        const double viol = std::max(low_viol, high_viol);
        if (viol > opts.v_tol_pu) {
            rep.voltage_violations++;
            if (viol > worst_v_margin) {
                worst_v_margin = viol;
                rep.worst_v_bus = i;
            }
        }
    }
    rep.voltage_ok = (rep.voltage_violations == 0);

    // 7. Generator P/Q bounds & total cost ($/hr)
    rep.gen_p_violations = 0;
    rep.gen_q_violations = 0;
    rep.total_gen_mw = 0.0;
    rep.total_cost_per_hr = 0.0;
    for (int g = 0; g < ng; ++g) {
        if (!grid.gens[g].in_service) continue;
        const double pg = rep.resolved_Pg_mw[g];
        const double qg = rep.resolved_Qg_mvar[g];
        rep.total_gen_mw += pg;
        rep.total_cost_per_hr += grid.gens[g].c2 * pg * pg +
                                 grid.gens[g].c1 * pg +
                                 grid.gens[g].c0;
        if (pg < grid.gens[g].p_min - opts.gen_tol_mw ||
            pg > grid.gens[g].p_max + opts.gen_tol_mw) {
            rep.gen_p_violations++;
        }
        if (qg < grid.gens[g].q_min - opts.gen_tol_mw ||
            qg > grid.gens[g].q_max + opts.gen_tol_mw) {
            rep.gen_q_violations++;
        }
    }
    rep.gen_bounds_ok = (rep.gen_p_violations == 0 && rep.gen_q_violations == 0);

    rep.total_load_mw = 0.0;
    for (int i = 0; i < n; ++i) rep.total_load_mw += grid.buses[i].pd_mw;
    rep.total_loss_mw = rep.total_gen_mw - rep.total_load_mw;

    // 8. Branch thermal MVA flow check S_ij <= S_max
    rep.line_s_mva.assign(nl, 0.0);
    rep.thermal_violations = 0;
    rep.max_line_loading_pct = 0.0;
    rep.worst_line_idx = -1;

    for (int l = 0; l < nl; ++l) {
        const auto& br = grid.branches[l];
        if (!br.in_service) continue;
        const std::complex<double> vf = std::polar(sol.V[br.from], sol.theta[br.from]);
        const std::complex<double> vt = std::polar(sol.V[br.to], sol.theta[br.to]);

        const std::complex<double> z(br.r, br.x);
        const std::complex<double> ys = std::complex<double>(1.0, 0.0) / z;
        const std::complex<double> ysh(0.0, 0.5 * br.b);
        const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
        const std::complex<double> a = std::polar(tap_mag, br.shift_rad);
        const double a2 = tap_mag * tap_mag;

        const std::complex<double> ift = ((ys + ysh) / a2) * vf - (ys / std::conj(a)) * vt;
        const std::complex<double> itf = (-ys / a) * vf + (ys + ysh) * vt;

        const double s_ft = std::abs(vf * std::conj(ift)) * grid.base_mva;
        const double s_tf = std::abs(vt * std::conj(itf)) * grid.base_mva;
        const double s_max_flow = std::max(s_ft, s_tf);
        rep.line_s_mva[l] = s_max_flow;

        if (br.rate_a_mva > 0.0) {
            const double loading_pct = 100.0 * s_max_flow / br.rate_a_mva;
            if (loading_pct > rep.max_line_loading_pct) {
                rep.max_line_loading_pct = loading_pct;
                rep.worst_line_idx = l;
            }
            if (s_max_flow > br.rate_a_mva + opts.thermal_tol_mva) {
                rep.thermal_violations++;
            }
        }
    }
    rep.thermal_ok = (rep.thermal_violations == 0);

    // 9. Overall verdict
    rep.all_ok = rep.valid_finite && rep.kirchhoff_ok &&
                 (!opts.enforce_voltage_bounds || rep.voltage_ok) &&
                 (!opts.enforce_gen_bounds || rep.gen_bounds_ok) &&
                 (!opts.enforce_thermal_limits || rep.thermal_ok);
    return rep;
}

} // namespace oracle
} // namespace northstar
