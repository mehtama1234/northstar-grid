// ============================================================================
// NorthStar-Grid v5.0.0 — Adversarial Unit Tests for Frozen v5 Oracle
// Tests 16 adversarial & positive cases for:
//   - Continuation Power Flow (CPF) & Voltage Collapse Margin Verifier
//     (exact scaled Kirchhoff < 1e-10, monotonic loading, lambda_max + delta
//      beyond collapse, MW margin, weakest bus voltage)
//   - Stochastic Multi-Scenario AC-OPF Verifier
//     (base + S scenarios v1 oracle PASS, recourse ramp limits, exact
//      E[Cost] & CVaR_95 < 1e-6, probability normalization)
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v5_oracle.hpp"
#include "../solvers/v9_continuation_pf.hpp"
#include "../solvers/v10_stochastic_ac_opf.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace northstar;
using namespace northstar::solvers;

static int g_passed = 0;
static int g_failed = 0;

static void check(bool cond, const char* name) {
    if (cond) {
        std::cout << "  [PASS] " << name << "\n";
        g_passed++;
    } else {
        std::cerr << "  [FAIL] " << name << "\n";
        g_failed++;
    }
}

int main() {
    std::cout << "=== NorthStar-Grid v5.0.0 Adversarial v5 Oracle Tests ===\n";

    // ------------------------------------------------------------------------
    // Part A: Continuation Power Flow (CPF) Verifier Tests (T01..T08)
    // ------------------------------------------------------------------------
    const Grid g14 = data::make_ieee14();
    const Grid g30 = data::make_ieee30();
    const CPFResult cpf14 = solve_v9_continuation_pf(g14);
    const CPFResult cpf30 = solve_v9_continuation_pf(g30);

    // T01: Valid CPF on IEEE-14 accepted
    {
        auto rep = oracle_v5::verify_cpf(g14, cpf14);
        check(rep.all_ok && rep.monotonic_ok && rep.kirchhoff_ok &&
              rep.beyond_collapse_ok && rep.margin_ok && rep.weakest_bus_ok &&
              rep.max_mismatch_pu < 1e-10 && cpf14.lambda_max > 1.0,
              "T01: Valid IEEE-14 CPF P-V nose curve accepted (< 1e-10 p.u., beyond-nose singular)");
    }

    // T02: Valid CPF on IEEE-30 accepted
    {
        auto rep = oracle_v5::verify_cpf(g30, cpf30);
        check(rep.all_ok && rep.monotonic_ok && rep.kirchhoff_ok &&
              rep.beyond_collapse_ok && rep.margin_ok && rep.weakest_bus_ok &&
              rep.max_mismatch_pu < 1e-10 && cpf30.lambda_max > 1.0,
              "T02: Valid IEEE-30 CPF P-V nose curve accepted (< 1e-10 p.u., beyond-nose singular)");
    }

    // T03: Wrong scaled Kirchhoff residual (> 1e-10) rejected
    {
        CPFResult bad = cpf14;
        const size_t mid = bad.points.size() / 2;
        bad.points[mid].V[3] += 1e-4; // Perturb PQ bus voltage -> breaks scaled Kirchhoff
        auto rep = oracle_v5::verify_cpf(g14, bad);
        check(!rep.all_ok && !rep.kirchhoff_ok && rep.max_mismatch_pu >= 1e-10,
              "T03: Wrong scaled Kirchhoff residual (> 1e-10 p.u.) rejected");
    }

    // T04: Non-monotonic CPF loading rejected
    {
        CPFResult non_mono = cpf14;
        if (non_mono.points.size() >= 4) {
            std::swap(non_mono.points[2], non_mono.points[3]);
        }
        auto rep = oracle_v5::verify_cpf(g14, non_mono);
        check(!rep.all_ok && !rep.monotonic_ok,
              "T04: Non-monotonic CPF loading sequence rejected");
    }

    // T05: Overstated lambda_max (claimed above true nose without valid AC solution) rejected
    {
        CPFResult over = cpf14;
        over.lambda_max += 0.25;
        over.points.back().lambda = over.lambda_max;
        over.max_load_mw = over.lambda_max * over.base_load_mw;
        over.margin_mw = (over.lambda_max - 1.0) * over.base_load_mw;
        auto rep = oracle_v5::verify_cpf(g14, over);
        check(!rep.all_ok && !rep.kirchhoff_ok,
              "T05: Overstated lambda_max (infeasible scaled Kirchhoff at claimed nose) rejected");
    }

    // T06: Understated lambda_max (stopped early where lambda_max + delta is still AC-feasible) rejected
    {
        CPFResult under = cpf14;
        const size_t cut = std::max<size_t>(5, under.points.size() / 2);
        under.points.resize(cut);
        under.lambda_max = under.points.back().lambda;
        under.max_load_mw = under.lambda_max * under.base_load_mw;
        under.margin_mw = (under.lambda_max - 1.0) * under.base_load_mw;
        int wb = 0;
        double wv = under.points.back().V[0];
        for (int i = 1; i < static_cast<int>(under.points.back().V.size()); ++i) {
            if (under.points.back().V[i] < wv) { wv = under.points.back().V[i]; wb = i; }
        }
        under.weakest_bus = wb;
        under.weakest_v_pu = wv;
        auto rep = oracle_v5::verify_cpf(g14, under);
        check(!rep.all_ok && rep.kirchhoff_ok && !rep.beyond_collapse_ok,
              "T06: Understated lambda_max (lambda_max + delta still AC-feasible) rejected");
    }

    // T07: Wrong MW stability margin & weakest bus voltage rejected
    {
        CPFResult wrong_m = cpf14;
        wrong_m.margin_mw += 5.0;
        auto rep1 = oracle_v5::verify_cpf(g14, wrong_m);

        CPFResult wrong_v = cpf14;
        wrong_v.weakest_v_pu += 0.01;
        auto rep2 = oracle_v5::verify_cpf(g14, wrong_v);

        check(!rep1.all_ok && !rep1.margin_ok && !rep2.all_ok && !rep2.weakest_bus_ok,
              "T07: Wrong MW stability margin & wrong weakest bus voltage rejected");
    }

    // T08: Non-finite / negative voltage in CPF trajectory rejected
    {
        CPFResult nan_cpf = cpf14;
        nan_cpf.points[1].V[4] = std::numeric_limits<double>::quiet_NaN();
        auto rep1 = oracle_v5::verify_cpf(g14, nan_cpf);

        CPFResult neg_cpf = cpf14;
        neg_cpf.points[1].V[4] = -0.95;
        auto rep2 = oracle_v5::verify_cpf(g14, neg_cpf);

        check(!rep1.all_ok && !rep1.valid_inputs && !rep2.all_ok && !rep2.valid_inputs,
              "T08: NaN and non-positive voltage in CPF trajectory rejected");
    }

    // ------------------------------------------------------------------------
    // Part B: Stochastic Multi-Scenario AC-OPF Verifier Tests (T09..T16)
    // ------------------------------------------------------------------------
    Grid s_base;
    std::vector<StochasticScenario> s_scens;
    std::vector<double> s_rmax;
    make_ieee30_stochastic_suite(s_base, s_scens, s_rmax);

    const StochasticOPFBenchmarkResult stoch_res =
        solve_v10_stochastic_ac_opf(s_base, s_scens, s_rmax, 0.25, 45);
    const StochasticOPFSolution& good_sol = stoch_res.stoch_solution;

    // T09: Valid Stochastic Multi-Scenario AC-OPF (S=5) on IEEE-30 accepted
    {
        auto rep = oracle_v5::verify_stochastic_opf(s_base, s_scens, s_rmax, good_sol);
        check(rep.all_ok && rep.base_oracle_ok && rep.all_scenarios_ok &&
              rep.scenarios_passed == 5 && rep.ramp_limits_ok &&
              rep.expected_cost_ok && rep.cvar_ok &&
              rep.expected_cost_err < 1e-6 && rep.cvar_95_err < 1e-6 &&
              stoch_res.stoch_expected_cost < stoch_res.det_expected_cost &&
              stoch_res.stoch_cvar_95 < stoch_res.det_cvar_95,
              "T09: Valid S=5 Stochastic AC-OPF accepted (6/6 v1 PASS, lower E[Cost] & CVaR_95)");
    }

    // T10: Violated recourse ramp limit |P_g^(s) - P_g^(0)| > R_max rejected
    {
        std::vector<double> tight_rmax = s_rmax;
        tight_rmax[1] = 0.05; // Force ramp violation on G1
        tight_rmax[0] = 0.05; // Force ramp violation on slack G0
        auto rep = oracle_v5::verify_stochastic_opf(s_base, s_scens, tight_rmax, good_sol);
        check(!rep.all_ok && !rep.ramp_limits_ok && rep.ramp_violations > 0,
              "T10: Violated recourse ramp limit |P_g^(s) - P_g^(0)| > R_max rejected");
    }

    // T11: Violated scenario thermal limit rejected
    {
        std::vector<StochasticScenario> tight_therm = s_scens;
        // Tighten branch 0 thermal limit in scenario 4 well below its actual flow
        tight_therm[4].scenario_grid.branches[0].rate_a_mva = 5.0;
        auto rep = oracle_v5::verify_stochastic_opf(s_base, tight_therm, s_rmax, good_sol);
        check(!rep.all_ok && !rep.all_scenarios_ok && rep.thermal_violations > 0,
              "T11: Violated scenario branch thermal limit rejected");
    }

    // T12: Violated scenario bus voltage bound rejected
    {
        std::vector<StochasticScenario> tight_v = s_scens;
        // Force impossible voltage band on bus 29 in scenario 2
        tight_v[2].scenario_grid.buses[29].v_min = 1.049;
        auto rep = oracle_v5::verify_stochastic_opf(s_base, tight_v, s_rmax, good_sol);
        check(!rep.all_ok && !rep.all_scenarios_ok && rep.voltage_violations > 0,
              "T12: Violated scenario bus voltage bound rejected");
    }

    // T13: Violated scenario Kirchhoff residual (> 1e-8) rejected
    {
        StochasticOPFSolution bad_k = good_sol;
        bad_k.scenario_sols[1].V[10] += 0.002;
        auto rep = oracle_v5::verify_stochastic_opf(s_base, s_scens, s_rmax, bad_k);
        check(!rep.all_ok && !rep.all_scenarios_ok && rep.worst_mismatch_pu >= 1e-8,
              "T13: Violated scenario Kirchhoff residual (> 1e-8 p.u.) rejected");
    }

    // T14: Wrong reported expected cost E[Cost] rejected
    {
        StochasticOPFSolution bad_ec = good_sol;
        bad_ec.reported_expected_cost += 0.05;
        auto rep = oracle_v5::verify_stochastic_opf(s_base, s_scens, s_rmax, bad_ec);
        check(!rep.all_ok && !rep.expected_cost_ok && rep.expected_cost_err >= 1e-6,
              "T14: Wrong reported expected cost E[Cost] rejected");
    }

    // T15: Wrong reported CVaR_95 rejected
    {
        StochasticOPFSolution bad_cvar = good_sol;
        bad_cvar.reported_cvar_95 -= 0.05;
        auto rep = oracle_v5::verify_stochastic_opf(s_base, s_scens, s_rmax, bad_cvar);
        check(!rep.all_ok && !rep.cvar_ok && rep.cvar_95_err >= 1e-6,
              "T15: Wrong reported CVaR_95 rejected");
    }

    // T16: Scenario probabilities not summing to 1.0 rejected
    {
        std::vector<StochasticScenario> bad_prob = s_scens;
        bad_prob[0].probability += 0.10;
        auto rep = oracle_v5::verify_stochastic_opf(s_base, bad_prob, s_rmax, good_sol);
        check(!rep.all_ok && !rep.probabilities_ok,
              "T16: Scenario probabilities not summing to 1.0 rejected");
    }

    std::cout << "=== v5 Oracle Tests Summary: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
