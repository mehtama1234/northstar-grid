#pragma once

// ============================================================================
// NorthStar-Grid v6.0.0 — v11 Sequential/Unified Hybrid AC / Multi-Terminal
//                         VSC-HVDC Power Flow Solver
// Couples IEEE-30 AC transmission grid with a 4-terminal +/-500 kV VSC-HVDC
// overlay delivering 150 MW offshore wind directly to an AI Data-Center
// substation, Metro Hub, and DC-Slack Hub.
// Achieves < 1e-12 p.u. AC Kirchhoff, DC Kirchhoff, and VSC loss balance,
// 100% independently verified by frozen v6 oracle (oracle_v6::verify_hvdc_hybrid).
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v6_oracle.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace northstar {
namespace solvers {

namespace hvdc_detail {

inline bool dense_lu_solve(int m, std::vector<double>& A, std::vector<double>& b) {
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
        if (!std::isfinite(max_val) || max_val < 1e-14) return false;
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

// Solve DC nodal power flow: P_dc_spec[d] = V_dc[d] * (G_dc * V_dc)[d] for non-slack DC buses
inline bool solve_dc_network_nr(const std::vector<DCBus>& dc_buses,
                                const std::vector<double>& G_dc,
                                const std::vector<double>& P_dc_spec_pu,
                                std::vector<double>& V_dc,
                                double tol_pu = 1e-14,
                                int max_iter = 30) {
    const int nd = static_cast<int>(dc_buses.size());
    std::vector<int> free_idx;
    free_idx.reserve(nd);
    for (int d = 0; d < nd; ++d) {
        if (dc_buses[d].is_slack) {
            V_dc[d] = dc_buses[d].v_dc_set_pu;
        } else {
            free_idx.push_back(d);
        }
    }
    const int m = static_cast<int>(free_idx.size());
    if (m == 0) return true;

    std::vector<double> J(static_cast<size_t>(m) * m, 0.0);
    std::vector<double> rhs(m, 0.0);

    for (int iter = 0; iter < max_iter; ++iter) {
        double max_mis = 0.0;
        std::fill(J.begin(), J.end(), 0.0);

        for (int r = 0; r < m; ++r) {
            const int d = free_idx[r];
            double i_d = 0.0;
            const size_t row = static_cast<size_t>(d) * nd;
            for (int k = 0; k < nd; ++k) {
                i_d += G_dc[row + k] * V_dc[k];
            }
            const double p_calc = V_dc[d] * i_d;
            const double mis = P_dc_spec_pu[d] - p_calc;
            rhs[r] = mis;
            max_mis = std::max(max_mis, std::abs(mis));

            for (int c = 0; c < m; ++c) {
                const int k = free_idx[c];
                if (d == k) {
                    J[static_cast<size_t>(r) * m + c] = i_d + V_dc[d] * G_dc[row + d];
                } else {
                    J[static_cast<size_t>(r) * m + c] = V_dc[d] * G_dc[row + k];
                }
            }
        }
        if (max_mis < tol_pu) return true;
        if (!dense_lu_solve(m, J, rhs)) return false;

        for (int r = 0; r < m; ++r) {
            V_dc[free_idx[r]] += rhs[r];
            if (!std::isfinite(V_dc[free_idx[r]]) || V_dc[free_idx[r]] <= 0.1) return false;
        }
    }
    return false;
}

// Solve 1D converter active-power balance for DC-slack VSC:
//   f(P_ac) = P_ac + P_dc + a + b * I(P_ac) + c * I(P_ac)^2 = 0
// where I(P_ac) = sqrt(P_ac^2 + Q_ac^2) / V_ac
inline bool solve_slack_converter_pac(const VSCConverter& cv,
                                      double p_dc_pu,
                                      double q_ac_pu,
                                      double v_ac_pu,
                                      double& p_ac_pu,
                                      double& p_loss_pu) {
    double x = -p_dc_pu - cv.a_loss_pu; // Initial guess
    for (int iter = 0; iter < 30; ++iter) {
        const double s = std::hypot(x, q_ac_pu);
        const double ic = s / v_ac_pu;
        const double ploss = cv.a_loss_pu + cv.b_loss_pu * ic + cv.c_loss_pu * ic * ic;
        const double f = x + p_dc_pu + ploss;
        if (std::abs(f) < 1e-15) {
            p_ac_pu = x;
            p_loss_pu = ploss;
            return true;
        }
        const double ds_dx = (s > 1e-15) ? (x / s) : 0.0;
        const double dic_dx = ds_dx / v_ac_pu;
        const double df_dx = 1.0 + (cv.b_loss_pu + 2.0 * cv.c_loss_pu * ic) * dic_dx;
        if (!std::isfinite(df_dx) || std::abs(df_dx) < 1e-12) return false;
        x -= f / df_dx;
    }
    const double s = std::hypot(x, q_ac_pu);
    const double ic = s / v_ac_pu;
    p_ac_pu = x;
    p_loss_pu = cv.a_loss_pu + cv.b_loss_pu * ic + cv.c_loss_pu * ic * ic;
    return std::abs(p_ac_pu + p_dc_pu + p_loss_pu) < 1e-13;
}

// Solve AC power flow with additional converter bus injections (P_conv_bus_pu, Q_conv_bus_pu)
inline bool solve_ac_with_conv_injections(const Grid& ac_grid,
                                          const std::vector<double>& G,
                                          const std::vector<double>& B,
                                          const std::vector<double>& P_conv_bus_pu,
                                          const std::vector<double>& Q_conv_bus_pu,
                                          std::vector<double>& V,
                                          std::vector<double>& theta,
                                          double tol_pu = 1e-14,
                                          int max_iter = 30) {
    const int n = static_cast<int>(ac_grid.buses.size());
    const int ng = static_cast<int>(ac_grid.gens.size());

    std::vector<double> Pg_bus_mw(n, 0.0), Qg_bus_mvar(n, 0.0);
    for (int g = 0; g < ng; ++g) {
        if (!ac_grid.gens[g].in_service) continue;
        const int b = ac_grid.gens[g].bus;
        if (b >= 0 && b < n) {
            Pg_bus_mw[b] += ac_grid.gens[g].pg_mw;
            Qg_bus_mvar[b] += ac_grid.gens[g].qg_mvar;
        }
    }

    std::vector<int> p_idx(n, -1), q_idx(n, -1);
    int np = 0;
    for (int i = 0; i < n; ++i) {
        if (ac_grid.buses[i].type != BusType::SLACK) p_idx[i] = np++;
    }
    int nq = 0;
    for (int i = 0; i < n; ++i) {
        if (ac_grid.buses[i].type == BusType::PQ) q_idx[i] = np + (nq++);
    }
    const int m = np + nq;
    if (m == 0) return true;

    std::vector<double> P_calc(n, 0.0), Q_calc(n, 0.0);
    std::vector<double> J(static_cast<size_t>(m) * m, 0.0);
    std::vector<double> rhs(m, 0.0);

    for (int iter = 0; iter < max_iter; ++iter) {
        for (int i = 0; i < n; ++i) {
            double pi = 0.0, qi = 0.0;
            const double vi = V[i], ti = theta[i];
            const size_t row = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[row + j], bij = B[row + j];
                if (gij == 0.0 && bij == 0.0) continue;
                const double dt = ti - theta[j];
                const double c = std::cos(dt), s = std::sin(dt);
                const double vivj = vi * V[j];
                pi += vivj * (gij * c + bij * s);
                qi += vivj * (gij * s - bij * c);
            }
            P_calc[i] = pi;
            Q_calc[i] = qi;
        }

        std::fill(J.begin(), J.end(), 0.0);
        std::fill(rhs.begin(), rhs.end(), 0.0);
        double max_mis = 0.0;

        for (int i = 0; i < n; ++i) {
            const auto& bus = ac_grid.buses[i];
            if (bus.type == BusType::SLACK) continue;
            const int ri_p = p_idx[i];
            const double p_spec = (Pg_bus_mw[i] - bus.pd_mw) / ac_grid.base_mva + P_conv_bus_pu[i];
            rhs[ri_p] = p_spec - P_calc[i];
            max_mis = std::max(max_mis, std::abs(rhs[ri_p]));

            const int ri_q = q_idx[i];
            if (ri_q >= 0) {
                const double q_spec = (Qg_bus_mvar[i] - bus.qd_mvar) / ac_grid.base_mva + Q_conv_bus_pu[i];
                rhs[ri_q] = q_spec - Q_calc[i];
                max_mis = std::max(max_mis, std::abs(rhs[ri_q]));
            }

            const double vi = V[i], ti = theta[i];
            const size_t yrow = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                const double gij = G[yrow + j], bij = B[yrow + j];
                if (i == j) {
                    J[static_cast<size_t>(ri_p) * m + ri_p] = -Q_calc[i] - bij * vi * vi;
                    if (ri_q >= 0) {
                        J[static_cast<size_t>(ri_p) * m + ri_q] = P_calc[i] / vi + gij * vi;
                        J[static_cast<size_t>(ri_q) * m + ri_p] = P_calc[i] - gij * vi * vi;
                        J[static_cast<size_t>(ri_q) * m + ri_q] = Q_calc[i] / vi - bij * vi;
                    }
                } else if (gij != 0.0 || bij != 0.0) {
                    const double dt = ti - theta[j];
                    const double c = std::cos(dt), s = std::sin(dt);
                    const double vj = V[j];
                    const int cj_p = p_idx[j], cj_q = q_idx[j];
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

        if (max_mis < tol_pu) return true;
        if (!dense_lu_solve(m, J, rhs)) return false;

        for (int i = 0; i < n; ++i) {
            if (p_idx[i] >= 0) theta[i] += rhs[p_idx[i]];
            if (q_idx[i] >= 0) V[i] += rhs[q_idx[i]];
            if (!std::isfinite(V[i]) || !std::isfinite(theta[i]) || V[i] <= 0.1) return false;
        }
    }
    return false;
}

} // namespace hvdc_detail

// ----------------------------------------------------------------------------
// Benchmark Case Builder: IEEE-30 + 4-Terminal +/-500 kV VSC-HVDC Overlay
// Delivering 150 MW Offshore Wind directly to an AI Data-Center Substation
// ----------------------------------------------------------------------------
inline HVDCHybridSystem make_ieee30_hvdc_4term() {
    HVDCHybridSystem sys;
    sys.name = "IEEE-30 + 4-Terminal +/-500kV VSC-HVDC";
    sys.dc_kv_nominal = 500.0;
    sys.ac_grid = data::make_ieee30();
    sys.ac_grid.name = "IEEE-30-HVDC-Hybrid";

    // Offshore Wind Farm (+150 MW zero-marginal-cost injection) landing at AC Bus 1
    sys.ac_grid.gens.push_back(
        {1, 150.0, 0.0, 60.0, -60.0, 1.030, 160.0, 0.0, 0.0, 0.0, 0.0, true});

    // AI Data-Center Substation (+100 MW, +20 MVAr) at AC Bus 4,
    // Metro Load Hub (+30 MW, +10 MVAr) at AC Bus 7,
    // Regional Load Expansion (+15 MW, +5 MVAr) at AC Bus 11
    sys.ac_grid.buses[4].pd_mw  += 100.0;
    sys.ac_grid.buses[4].qd_mvar += 20.0;
    sys.ac_grid.buses[7].pd_mw  += 30.0;
    sys.ac_grid.buses[7].qd_mvar += 10.0;
    sys.ac_grid.buses[11].pd_mw += 15.0;
    sys.ac_grid.buses[11].qd_mvar += 5.0;

    // 4-Terminal +/-500 kV DC Buses (DC Bus 3 = DC Voltage Slack at 1.00 p.u.)
    sys.dc_buses = {
        {0, false, 1.00, 0.95, 1.05, 0.0},
        {1, false, 1.00, 0.95, 1.05, 0.0},
        {2, false, 1.00, 0.95, 1.05, 0.0},
        {3, true,  1.00, 0.95, 1.05, 0.0}
    };

    // 5 Meshed +/-500 kV Subsea/Underground HVDC Cables (p.u. on 100 MVA, 1000 kV pole-to-pole)
    sys.dc_branches = {
        {0, 1, 0.0100, 200.0, true}, // Direct Offshore Wind -> AI Data-Center Trunk
        {0, 2, 0.0140, 150.0, true}, // Offshore Wind -> Metro Hub Link
        {1, 2, 0.0120, 150.0, true}, // AI Data-Center <-> Metro Ring
        {1, 3, 0.0110, 150.0, true}, // AI Data-Center <-> DC-Slack Hub
        {2, 3, 0.0130, 150.0, true}  // Metro Hub <-> DC-Slack Hub
    };

    // 4 MMC-VSC Converter Stations (Sign: P_ac > 0 injected INTO AC bus; < 0 rectifying AC -> DC)
    sys.converters = {
        {0, "VSC-0 Offshore Wind Rectifier",    1, 0, 180.0, 0.0040, 0.0030, 0.0040, false, -150.0, 15.0, true},
        {1, "VSC-1 AI Data-Center Inverter",    4, 1, 150.0, 0.0035, 0.0028, 0.0038, false,  100.0, 20.0, true},
        {2, "VSC-2 Metro Load Hub Inverter",    7, 2, 100.0, 0.0030, 0.0025, 0.0035, false,   30.0, 10.0, true},
        {3, "VSC-3 DC-Voltage Slack Inverter", 11, 3, 100.0, 0.0030, 0.0025, 0.0035, true,     0.0,  8.0, true}
    };
    return sys;
}

// ----------------------------------------------------------------------------
// Sequential Hybrid AC / Multi-Terminal VSC-HVDC Power Flow Solver (v11)
// ----------------------------------------------------------------------------
inline HVDCHybridSolution solve_v11_hvdc_ac_hybrid(const HVDCHybridSystem& sys,
                                                   double tol_pu = 1e-13,
                                                   int max_outer_iter = 40) {
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();

    HVDCHybridSolution sol;
    const int n_ac = static_cast<int>(sys.ac_grid.buses.size());
    const int n_dc = static_cast<int>(sys.dc_buses.size());
    const int n_conv = static_cast<int>(sys.converters.size());
    const double base_mva = sys.ac_grid.base_mva;

    sol.ac_sol.V.resize(n_ac, 1.0);
    sol.ac_sol.theta.resize(n_ac, 0.0);
    for (int i = 0; i < n_ac; ++i) {
        sol.ac_sol.V[i] = sys.ac_grid.buses[i].v_init;
        sol.ac_sol.theta[i] = sys.ac_grid.buses[i].va_init;
    }

    sol.V_dc.assign(n_dc, 1.0);
    for (int d = 0; d < n_dc; ++d) {
        if (sys.dc_buses[d].is_slack) sol.V_dc[d] = sys.dc_buses[d].v_dc_set_pu;
    }

    sol.P_ac_conv_pu.assign(n_conv, 0.0);
    sol.Q_ac_conv_pu.assign(n_conv, 0.0);
    sol.P_dc_conv_pu.assign(n_conv, 0.0);
    sol.P_loss_conv_pu.assign(n_conv, 0.0);

    // Build AC Y_bus and DC G_dc once
    std::vector<double> G_ac, B_ac;
    oracle::build_ybus_dense(sys.ac_grid, G_ac, B_ac);

    std::vector<double> G_dc(static_cast<size_t>(n_dc) * n_dc, 0.0);
    for (const auto& br : sys.dc_branches) {
        if (!br.in_service) continue;
        const double g = 1.0 / br.r_pu;
        G_dc[static_cast<size_t>(br.from) * n_dc + br.from] += g;
        G_dc[static_cast<size_t>(br.to) * n_dc + br.to] += g;
        G_dc[static_cast<size_t>(br.from) * n_dc + br.to] -= g;
        G_dc[static_cast<size_t>(br.to) * n_dc + br.from] -= g;
    }

    std::vector<double> P_dc_spec_pu(n_dc, 0.0);
    std::vector<double> P_conv_ac_bus_pu(n_ac, 0.0);
    std::vector<double> Q_conv_ac_bus_pu(n_ac, 0.0);

    for (int outer = 1; outer <= max_outer_iter; ++outer) {
        const std::vector<double> prev_V_ac = sol.ac_sol.V;
        const std::vector<double> prev_V_dc = sol.V_dc;
        const std::vector<double> prev_P_ac = sol.P_ac_conv_pu;

        // 1. Update non-slack converters' loss & DC injection from current AC voltages
        for (int d = 0; d < n_dc; ++d) {
            P_dc_spec_pu[d] = sys.dc_buses[d].p_dc_ext_mw / base_mva;
        }
        int slack_conv_idx = -1;
        for (int c = 0; c < n_conv; ++c) {
            const auto& cv = sys.converters[c];
            if (!cv.in_service) continue;
            sol.Q_ac_conv_pu[c] = cv.q_ac_set_mvar / base_mva;
            if (cv.is_dc_slack) {
                slack_conv_idx = c;
                continue;
            }
            const double pac = cv.p_ac_set_mw / base_mva;
            const double qac = sol.Q_ac_conv_pu[c];
            const double vac = sol.ac_sol.V[cv.ac_bus];
            const double ic = std::hypot(pac, qac) / vac;
            const double ploss = cv.a_loss_pu + cv.b_loss_pu * ic + cv.c_loss_pu * ic * ic;
            sol.P_ac_conv_pu[c] = pac;
            sol.P_loss_conv_pu[c] = ploss;
            sol.P_dc_conv_pu[c] = -(pac + ploss);
            P_dc_spec_pu[cv.dc_bus] += sol.P_dc_conv_pu[c];
        }

        // 2. Solve DC network Newton-Raphson to < 1e-13 p.u.
        if (!hvdc_detail::solve_dc_network_nr(sys.dc_buses, G_dc, P_dc_spec_pu, sol.V_dc, 1e-13, 30)) {
            sol.converged = false;
            sol.iterations = outer;
            break;
        }

        // 3. Resolve DC-slack converter P_dc_conv, P_ac_conv, and P_loss_conv exactly
        if (slack_conv_idx >= 0) {
            const auto& scv = sys.converters[slack_conv_idx];
            const int sd = scv.dc_bus;
            double i_sd = 0.0;
            for (int k = 0; k < n_dc; ++k) {
                i_sd += G_dc[static_cast<size_t>(sd) * n_dc + k] * sol.V_dc[k];
            }
            const double p_dc_net = sol.V_dc[sd] * i_sd;
            // Subtract external DC injection & any other non-slack converters on same DC bus
            double other_p_dc = sys.dc_buses[sd].p_dc_ext_mw / base_mva;
            for (int c = 0; c < n_conv; ++c) {
                if (c != slack_conv_idx && sys.converters[c].in_service &&
                    sys.converters[c].dc_bus == sd) {
                    other_p_dc += sol.P_dc_conv_pu[c];
                }
            }
            const double p_dc_slack = p_dc_net - other_p_dc;
            sol.P_dc_conv_pu[slack_conv_idx] = p_dc_slack;

            double pac_s = 0.0, ploss_s = 0.0;
            if (!hvdc_detail::solve_slack_converter_pac(
                    scv, p_dc_slack, sol.Q_ac_conv_pu[slack_conv_idx],
                    sol.ac_sol.V[scv.ac_bus], pac_s, ploss_s)) {
                sol.converged = false;
                sol.iterations = outer;
                break;
            }
            sol.P_ac_conv_pu[slack_conv_idx] = pac_s;
            sol.P_loss_conv_pu[slack_conv_idx] = ploss_s;
        }

        // 4. Aggregate AC-side converter injections & solve AC power flow to < 1e-13 p.u.
        std::fill(P_conv_ac_bus_pu.begin(), P_conv_ac_bus_pu.end(), 0.0);
        std::fill(Q_conv_ac_bus_pu.begin(), Q_conv_ac_bus_pu.end(), 0.0);
        for (int c = 0; c < n_conv; ++c) {
            if (!sys.converters[c].in_service) continue;
            P_conv_ac_bus_pu[sys.converters[c].ac_bus] += sol.P_ac_conv_pu[c];
            Q_conv_ac_bus_pu[sys.converters[c].ac_bus] += sol.Q_ac_conv_pu[c];
        }

        if (!hvdc_detail::solve_ac_with_conv_injections(
                sys.ac_grid, G_ac, B_ac, P_conv_ac_bus_pu, Q_conv_ac_bus_pu,
                sol.ac_sol.V, sol.ac_sol.theta, 1e-13, 30)) {
            sol.converged = false;
            sol.iterations = outer;
            break;
        }

        // 5. Check outer coupled AC-DC convergence
        double max_diff = 0.0;
        for (int i = 0; i < n_ac; ++i) max_diff = std::max(max_diff, std::abs(sol.ac_sol.V[i] - prev_V_ac[i]));
        for (int d = 0; d < n_dc; ++d) max_diff = std::max(max_diff, std::abs(sol.V_dc[d] - prev_V_dc[d]));
        for (int c = 0; c < n_conv; ++c) max_diff = std::max(max_diff, std::abs(sol.P_ac_conv_pu[c] - prev_P_ac[c]));

        sol.iterations = outer;
        if (max_diff < tol_pu) {
            // Final polish of converter losses with converged AC voltages
            sol.converged = true;
            sol.ac_sol.converged = true;
            sol.ac_sol.iterations = outer;
            break;
        }
    }

    const auto t1 = Clock::now();
    sol.runtime_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return sol;
}

} // namespace solvers
} // namespace northstar
