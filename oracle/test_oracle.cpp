// ============================================================================
// NorthStar-Grid v1.0.0 — Adversarial Unit Tests for Frozen Physics Oracle
// Proves the oracle accepts exact valid AC power flow and REJECTS:
//   1. Voltage violations (V < 0.95 or V > 1.05)
//   2. Thermal line overloads (S_ij > S_max)
//   3. Kirchhoff mismatch > 1e-8 p.u.
//   4. Generator P/Q bound violations
//   5. NaN / Inf / non-positive V
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace northstar;

static Grid make_3bus_test_grid() {
    Grid g;
    g.name = "test_3bus";
    g.base_mva = 100.0;

    // Bus 0: SLACK, Bus 1: PV, Bus 2: PQ
    g.buses = {
        {0, BusType::SLACK, 0.0,  0.0, 0.0, 0.0, 1.02, 0.0, 0.95, 1.05},
        {1, BusType::PV,   20.0, 10.0, 0.0, 0.0, 1.01, 0.0, 0.95, 1.05},
        {2, BusType::PQ,   90.0, 30.0, 0.0, 0.0, 1.00, 0.0, 0.95, 1.05}
    };

    g.branches = {
        {0, 1, 0.02, 0.08, 0.02, 120.0, 1.0, 0.0, true},
        {0, 2, 0.03, 0.10, 0.02, 120.0, 1.0, 0.0, true},
        {1, 2, 0.02, 0.06, 0.02, 120.0, 1.0, 0.0, true}
    };

    g.gens = {
        {0, 50.0, 0.0, 150.0, -100.0, 1.02, 200.0, 0.0, 0.02, 25.0, 100.0, true},
        {1, 60.0, 0.0, 150.0, -100.0, 1.01, 150.0, 0.0, 0.015, 22.0, 80.0, true}
    };
    return g;
}

// Tiny self-contained 3-bus NR solver just to generate a golden exact solution
static PowerFlowSolution solve_3bus_golden(const Grid& g) {
    std::vector<double> G, B;
    oracle::build_ybus_dense(g, G, B);
    PowerFlowSolution sol;
    sol.V = {1.02, 1.01, 1.00};
    sol.theta = {0.0, 0.0, 0.0};

    // Unknowns: x = [theta1, theta2, V2]
    const double P1_spec = (g.gens[1].pg_mw - g.buses[1].pd_mw) / g.base_mva;
    const double P2_spec = -g.buses[2].pd_mw / g.base_mva;
    const double Q2_spec = -g.buses[2].qd_mvar / g.base_mva;

    auto eval_f = [&](const std::vector<double>& V, const std::vector<double>& th, double f[3]) {
        auto calc_pq = [&](int i, double& p, double& q) {
            p = 0.0; q = 0.0;
            for (int j = 0; j < 3; ++j) {
                double dt = th[i] - th[j];
                double c = std::cos(dt), s = std::sin(dt);
                p += V[i] * V[j] * (G[i * 3 + j] * c + B[i * 3 + j] * s);
                q += V[i] * V[j] * (G[i * 3 + j] * s - B[i * 3 + j] * c);
            }
        };
        double p1, q1, p2, q2;
        calc_pq(1, p1, q1);
        calc_pq(2, p2, q2);
        f[0] = P1_spec - p1;
        f[1] = P2_spec - p2;
        f[2] = Q2_spec - q2;
    };

    for (int it = 0; it < 20; ++it) {
        double f0[3];
        eval_f(sol.V, sol.theta, f0);
        if (std::max({std::abs(f0[0]), std::abs(f0[1]), std::abs(f0[2])}) < 1e-13) {
            sol.converged = true;
            sol.iterations = it;
            break;
        }
        double J[3][3];
        const double eps = 1e-7;
        for (int k = 0; k < 3; ++k) {
            auto Vp = sol.V;
            auto thp = sol.theta;
            if (k == 0) thp[1] += eps;
            else if (k == 1) thp[2] += eps;
            else Vp[2] += eps;
            double fp[3];
            eval_f(Vp, thp, fp);
            for (int r = 0; r < 3; ++r) {
                // f = spec - calc, so df/dx = -d(calc)/dx; we solve (-df/dx)*dx = f0
                J[r][k] = -(fp[r] - f0[r]) / eps;
            }
        }
        // Solve 3x3 J * dx = f0
        double A[3][4];
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) A[r][c] = J[r][c];
            A[r][3] = f0[r];
        }
        for (int c = 0; c < 3; ++c) {
            int piv = c;
            for (int r = c + 1; r < 3; ++r)
                if (std::abs(A[r][c]) > std::abs(A[piv][c])) piv = r;
            for (int k = c; k < 4; ++k) std::swap(A[c][k], A[piv][k]);
            for (int r = c + 1; r < 3; ++r) {
                double m = A[r][c] / A[c][c];
                for (int k = c; k < 4; ++k) A[r][k] -= m * A[c][k];
            }
        }
        double dx[3] = {0, 0, 0};
        for (int r = 2; r >= 0; --r) {
            double s = A[r][3];
            for (int c = r + 1; c < 3; ++c) s -= A[r][c] * dx[c];
            dx[r] = s / A[r][r];
        }
        sol.theta[1] += dx[0];
        sol.theta[2] += dx[1];
        sol.V[2] += dx[2];
    }
    return sol;
}

#define REQUIRE(cond, msg)                                                 \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::cerr << "[FAIL] " << (msg) << "\n";                       \
            return 1;                                                      \
        } else {                                                           \
            std::cout << "[PASS] " << (msg) << "\n";                       \
        }                                                                  \
    } while (0)

int main() {
    Grid g = make_3bus_test_grid();
    PowerFlowSolution golden = solve_3bus_golden(g);
    REQUIRE(golden.converged, "Golden 3-bus AC power flow converged");

    // Test 1: Valid solution MUST pass
    {
        auto rep = oracle::verify(g, golden);
        REQUIRE(rep.valid_finite && rep.kirchhoff_ok && rep.voltage_ok &&
                    rep.gen_bounds_ok && rep.thermal_ok && rep.all_ok,
                "Valid 3-bus solution accepted by oracle (max_mismatch=" +
                    std::to_string(rep.max_mismatch_pu) + ")");
        REQUIRE(rep.total_cost_per_hr > 0.0 && rep.total_loss_mw > 0.0,
                "Oracle computes positive cost and transmission losses");
    }

    // Test 2: Voltage violation (high V = 1.08 > 1.05) MUST be rejected
    {
        Grid g_hi = g;
        g_hi.buses[0].v_init = 1.08;
        g_hi.gens[0].vg_pu = 1.08;
        PowerFlowSolution sol_hi = golden;
        sol_hi.V[0] = 1.08;
        auto rep = oracle::verify(g_hi, sol_hi);
        REQUIRE(!rep.voltage_ok && !rep.all_ok && rep.voltage_violations >= 1,
                "Oracle REJECTS high voltage violation (V=1.08 > 1.05)");
    }

    // Test 3: Voltage violation (low V = 0.91 < 0.95) MUST be rejected
    {
        PowerFlowSolution sol_lo = golden;
        sol_lo.V[2] = 0.91;
        auto rep = oracle::verify(g, sol_lo);
        REQUIRE(!rep.voltage_ok && !rep.all_ok && rep.voltage_violations >= 1,
                "Oracle REJECTS low voltage violation (V=0.91 < 0.95)");
    }

    // Test 4: Thermal line overload MUST be rejected
    {
        Grid g_therm = g;
        g_therm.branches[2].rate_a_mva = 10.0; // Way below actual flow
        auto rep = oracle::verify(g_therm, golden);
        REQUIRE(rep.kirchhoff_ok && !rep.thermal_ok && !rep.all_ok &&
                    rep.thermal_violations >= 1,
                "Oracle REJECTS thermal line overload (S_ij > S_max)");
    }

    // Test 5: Kirchhoff mismatch > 1e-8 MUST be rejected
    {
        PowerFlowSolution sol_bad_k = golden;
        sol_bad_k.theta[2] += 1e-4; // Perturb angle -> mismatch >> 1e-8
        auto rep = oracle::verify(g, sol_bad_k);
        REQUIRE(!rep.kirchhoff_ok && !rep.all_ok && rep.max_mismatch_pu > 1e-8,
                "Oracle REJECTS Kirchhoff mismatch > 1e-8 p.u.");
    }

    // Test 6: Generator P/Q bound violation MUST be rejected
    {
        Grid g_gen = g;
        g_gen.gens[0].p_max = 10.0; // Slack gen actually supplies ~51 MW
        auto rep = oracle::verify(g_gen, golden);
        REQUIRE(rep.kirchhoff_ok && !rep.gen_bounds_ok && !rep.all_ok &&
                    rep.gen_p_violations >= 1,
                "Oracle REJECTS generator active power bound violation");
    }

    // Test 7: NaN and Inf MUST be rejected
    {
        PowerFlowSolution sol_nan = golden;
        sol_nan.V[2] = std::numeric_limits<double>::quiet_NaN();
        auto rep_nan = oracle::verify(g, sol_nan);
        REQUIRE(!rep_nan.valid_finite && !rep_nan.all_ok,
                "Oracle REJECTS NaN voltage");

        PowerFlowSolution sol_inf = golden;
        sol_inf.theta[1] = std::numeric_limits<double>::infinity();
        auto rep_inf = oracle::verify(g, sol_inf);
        REQUIRE(!rep_inf.valid_finite && !rep_inf.all_ok,
                "Oracle REJECTS Inf angle");
    }

    std::cout << "ALL ADVERSARIAL ORACLE TESTS PASSED.\n";
    return 0;
}
