// ============================================================================
// NorthStar-Grid v4.0.0 — Adversarial Unit Tests for Frozen v4 Oracle
// Tests 16 adversarial & positive cases for:
//   - AC WLS State Estimation Verifier (stationarity, exact J(x), slack ref)
//   - Chi-Square + r_N Bad-Data / Cyber-Attack Defense Verifier
//   - Optimal Transmission Switching (OTS) Connectivity, Physics & Cost Verifier
// Compiles cleanly under ASan + UBSan + -Wall -Wextra -Werror.
// ============================================================================

#include "../data/ieee_grids.hpp"
#include "../oracle/ac_powerflow_oracle.hpp"
#include "../oracle/grid_v4_oracle.hpp"
#include "../solvers/v1_sparse_nr.hpp"
#include "../solvers/v7_wls_state_estimation.hpp"
#include "../solvers/v8_ots_switching.hpp"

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
    std::cout << "=== NorthStar-Grid v4.0.0 Adversarial v4 Oracle Tests ===\n";

    // ------------------------------------------------------------------------
    // Part A: AC WLS State Estimation & Bad-Data Cyber-Attack Tests (T01..T10)
    // ------------------------------------------------------------------------
    const Grid g30 = data::make_ieee30();
    NRConfig nr_cfg;
    nr_cfg.tol_pu = 1e-12;
    const PowerFlowSolution true_sol = solve_v1_sparse_nr(g30, nr_cfg);
    const std::vector<Measurement> clean_meas = generate_scada_pmu_measurements(g30, true_sol, 202604);
    const WLSEstimate clean_est = solve_wls_state_estimation(g30, clean_meas);

    const int n30 = static_cast<int>(g30.buses.size());
    const double tau_clean = oracle_v4::chi2_threshold_99(static_cast<int>(clean_meas.size()) - (2 * n30 - 1));

    WLSOracleOptions wls_opts;
    wls_opts.chi2_threshold = tau_clean;
    wls_opts.expect_clean_chi2 = true;
    wls_opts.max_v_err_tol = 5e-3;
    wls_opts.true_V = true_sol.V;
    wls_opts.true_theta = true_sol.theta;

    // T01: Valid clean WLS state estimate accepted
    {
        auto rep = oracle_v4::verify_wls_state(g30, clean_meas, clean_est, wls_opts);
        check(rep.all_ok && rep.stationarity_ok && rep.objective_ok && rep.chi2_ok &&
              rep.accuracy_ok && rep.grad_inf_norm < 1e-6 && rep.max_v_err_pu < 5e-3,
              "T01: Valid clean AC WLS state estimate accepted (||H^T R^-1 r||_inf < 1e-6)");
    }

    // T02: Non-stationary WLS estimate rejected
    {
        WLSEstimate bad_est = clean_est;
        bad_est.V_hat[4] += 0.005; // perturb V => breaks normal-equation stationarity
        bad_est.reported_J = -1.0; // skip J check to isolate stationarity check
        auto rep = oracle_v4::verify_wls_state(g30, clean_meas, bad_est, wls_opts);
        check(!rep.all_ok && !rep.stationarity_ok && rep.grad_inf_norm >= 1e-6,
              "T02: Non-stationary WLS estimate (||H^T R^-1 r||_inf >= 1e-6) rejected");
    }

    // T03: Wrong/forged J(x) objective rejected
    {
        WLSEstimate forged = clean_est;
        forged.reported_J = clean_est.reported_J * 0.5 + 1.0;
        auto rep = oracle_v4::verify_wls_state(g30, clean_meas, forged, wls_opts);
        check(!rep.all_ok && rep.stationarity_ok && !rep.objective_ok,
              "T03: Forged / wrong WLS objective J(x) rejected");
    }

    // T04: Shifted slack reference angle rejected
    {
        WLSEstimate shifted = clean_est;
        shifted.theta_hat[0] += 0.01;
        auto rep = oracle_v4::verify_wls_state(g30, clean_meas, shifted, wls_opts);
        check(!rep.all_ok && !rep.valid_inputs,
              "T04: Shifted slack reference angle rejected");
    }

    // T05: Non-finite / non-positive V_hat rejected
    {
        WLSEstimate nan_est = clean_est;
        nan_est.V_hat[2] = std::numeric_limits<double>::quiet_NaN();
        auto rep1 = oracle_v4::verify_wls_state(g30, clean_meas, nan_est, wls_opts);
        WLSEstimate neg_est = clean_est;
        neg_est.V_hat[2] = -0.98;
        auto rep2 = oracle_v4::verify_wls_state(g30, clean_meas, neg_est, wls_opts);
        check(!rep1.all_ok && !rep1.valid_inputs && !rep2.all_ok && !rep2.valid_inputs,
              "T05: NaN and non-positive V_hat rejected");
    }

    // Build +25 sigma cyber-attack scenario on a heavily loaded line flow meter
    int spoof_idx = -1;
    double best_flow = -1.0;
    for (int k = 0; k < static_cast<int>(clean_meas.size()); ++k) {
        if (clean_meas[k].type == MeasType::P_FLOW_FROM && std::abs(clean_meas[k].z) > best_flow) {
            best_flow = std::abs(clean_meas[k].z);
            spoof_idx = k;
        }
    }
    std::vector<Measurement> attacked_meas = clean_meas;
    attacked_meas[spoof_idx].z += 25.0 * attacked_meas[spoof_idx].sigma;

    const BadDataDefenseResult golden_def = run_wls_bad_data_defense(g30, attacked_meas);

    BadDataOracleOptions bd_opts;
    bd_opts.max_v_err_tol = 5e-3;
    bd_opts.true_V = true_sol.V;
    bd_opts.true_theta = true_sol.theta;

    // T06: Valid +25 sigma bad-data cyber-attack detection & exact localization accepted
    {
        auto rep = oracle_v4::verify_bad_data_defense(g30, attacked_meas, {spoof_idx}, golden_def, bd_opts);
        check(rep.all_ok && rep.pre_wls_ok && rep.detection_ok && rep.localization_ok &&
              rep.post_wls_ok && rep.post_chi2_clean && rep.accuracy_ok &&
              rep.true_positives == 1 && rep.false_positives == 0 && rep.false_negatives == 0,
              "T06: Valid +25 sigma cyber-attack detection, localization & recovery accepted");
    }

    // T07: Missed bad-data cyber-attack rejected
    {
        BadDataDefenseResult missed = golden_def;
        missed.attack_detected = false;
        missed.identified_bad_indices.clear();
        missed.post_estimate = missed.pre_estimate;
        auto rep = oracle_v4::verify_bad_data_defense(g30, attacked_meas, {spoof_idx}, missed, bd_opts);
        check(!rep.all_ok && !rep.detection_ok && !rep.localization_ok && rep.false_negatives == 1,
              "T07: Missed bad-data cyber-attack rejected");
    }

    // T08: Wrong meter localization (misidentifying spoofed meter) rejected
    {
        BadDataDefenseResult wrong_id = golden_def;
        int innocent = (spoof_idx == 0) ? 1 : 0;
        wrong_id.identified_bad_indices = {innocent};
        auto rep = oracle_v4::verify_bad_data_defense(g30, attacked_meas, {spoof_idx}, wrong_id, bd_opts);
        check(!rep.all_ok && !rep.localization_ok && rep.false_positives == 1 && rep.false_negatives == 1,
              "T08: Misidentified spoofed meter index rejected");
    }

    // T09: False-positive attack alarm on clean telemetry rejected
    {
        BadDataDefenseResult fp_def = run_wls_bad_data_defense(g30, clean_meas);
        fp_def.attack_detected = true;
        fp_def.identified_bad_indices = {0};
        auto rep = oracle_v4::verify_bad_data_defense(g30, clean_meas, {}, fp_def, bd_opts);
        check(!rep.all_ok && !rep.detection_ok && !rep.localization_ok && rep.false_positives == 1,
              "T09: False-positive cyber-attack alarm on clean telemetry rejected");
    }

    // T10: Non-stationary post-removal WLS estimate rejected
    {
        BadDataDefenseResult bad_post = golden_def;
        bad_post.post_estimate.theta_hat[3] += 0.02;
        auto rep = oracle_v4::verify_bad_data_defense(g30, attacked_meas, {spoof_idx}, bad_post, bd_opts);
        check(!rep.all_ok && !rep.post_wls_ok && rep.grad_inf_post >= 1e-6,
              "T10: Non-stationary post-removal WLS estimate rejected");
    }

    // ------------------------------------------------------------------------
    // Part B: Optimal Transmission Switching (OTS) Oracle Tests (T11..T16)
    // ------------------------------------------------------------------------
    const Grid g14_ots = make_ieee14_ots();
    const OTSBenchmarkResult ots_res = solve_v8_ots_switching(g14_ots, 1, 2);

    // T11: Valid OTS solution on IEEE-14-OTS accepted
    {
        OTSOracleOptions ots_opts;
        ots_opts.min_savings_pct = 2.0;
        auto rep = oracle_v4::verify_ots(ots_res.base_opf_grid, ots_res.base_opf_sol,
                                         ots_res.best_candidate, ots_opts);
        check(rep.all_ok && rep.topology_connected && rep.base_pf_ok && rep.switched_pf_ok &&
              rep.cost_strictly_lower && rep.cost_savings_pct >= 2.0,
              "T11: Valid IEEE-14-OTS solution accepted (connected, Kirchhoff+thermal OK, >=2% savings)");
    }

    // T12: Disconnected OTS grid (isolating bus 7 via bridge branch 13, or isolating a load bus) rejected
    {
        // In IEEE-14, bus 13 has load 14.9 MW and is connected ONLY via branches 16 (8-13) and 19 (12-13).
        // Opening both branches 16 and 19 isolates load bus 13!
        OTSCandidate disc = ots_res.best_candidate;
        disc.opened_branches = {16, 19};
        disc.reported_savings_pct = -1.0;
        auto rep = oracle_v4::verify_ots(ots_res.base_opf_grid, ots_res.base_opf_sol, disc);
        check(!rep.all_ok && !rep.topology_connected && rep.isolated_buses >= 1 && rep.isolated_load_buses >= 1,
              "T12: Disconnected OTS grid (isolated load bus) rejected");
    }

    // T13: Overloaded OTS line (S_ij > S_max) rejected
    {
        Grid tight_base = ots_res.base_opf_grid;
        // Tighten branch 2 (1-2) below its post-switching flow while keeping base feasible or check switched_pf_ok
        // Even cleaner: tighten a line that carries higher flow after switching than before switching
        int br_sw = ots_res.best_candidate.opened_branches[0];
        int target_l = -1;
        for (int l = 0; l < static_cast<int>(tight_base.branches.size()); ++l) {
            if (l == br_sw) continue;
            double s_base = ots_res.oracle_report.base_pf_report.line_s_mva[l];
            double s_sw = ots_res.oracle_report.switched_pf_report.line_s_mva[l];
            if (s_sw > s_base + 2.0) {
                target_l = l;
                tight_base.branches[l].rate_a_mva = 0.5 * (s_base + s_sw);
                break;
            }
        }
        auto rep = oracle_v4::verify_ots(tight_base, ots_res.base_opf_sol, ots_res.best_candidate);
        check(target_l >= 0 && !rep.all_ok && rep.base_pf_ok && !rep.switched_pf_ok &&
              !rep.switched_pf_report.thermal_ok && rep.switched_pf_report.thermal_violations > 0,
              "T13: Overloaded OTS line (S_ij > S_max) rejected");
    }

    // T14: OTS Kirchhoff mismatch (> 1e-8 p.u.) rejected
    {
        OTSCandidate bad_k = ots_res.best_candidate;
        bad_k.switched_sol.theta[3] += 0.03;
        auto rep = oracle_v4::verify_ots(ots_res.base_opf_grid, ots_res.base_opf_sol, bad_k);
        check(!rep.all_ok && !rep.switched_pf_ok && !rep.switched_pf_report.kirchhoff_ok,
              "T14: OTS Kirchhoff mismatch (> 1e-8 p.u.) rejected");
    }

    // T15: Higher or equal OTS cost (no cost reduction vs baseline) rejected
    {
        // Construct a feasible switched topology whose dispatch is deliberately more expensive than baseline
        OTSCandidate pricey = ots_res.best_candidate;
        for (size_t g = 0; g < ots_res.base_opf_grid.gens.size(); ++g) {
            pricey.switched_pg_mw[g] = ots_res.base_opf_grid.gens[g].pg_mw;
        }
        // Shift 15 MW from cheap Gen 1 onto expensive Gen 2 (c1=38 vs 16)
        pricey.switched_pg_mw[1] = std::max(ots_res.base_opf_grid.gens[1].p_min, pricey.switched_pg_mw[1] - 15.0);
        pricey.switched_pg_mw[2] = std::min(ots_res.base_opf_grid.gens[2].p_max, pricey.switched_pg_mw[2] + 15.0);
        pricey.reported_savings_pct = -1.0;

        Grid sw_p = ots_res.base_opf_grid;
        for (int b : pricey.opened_branches) sw_p.branches[b].in_service = false;
        for (size_t g = 0; g < sw_p.gens.size(); ++g) sw_p.gens[g].pg_mw = pricey.switched_pg_mw[g];
        pricey.switched_sol = solve_v1_sparse_nr(sw_p, nr_cfg);

        auto rep = oracle_v4::verify_ots(ots_res.base_opf_grid, ots_res.base_opf_sol, pricey);
        check(!rep.all_ok && rep.switched_pf_ok && !rep.cost_strictly_lower,
              "T15: Higher-cost OTS dispatch (no cost reduction vs baseline) rejected");
    }

    // T16: Invalid / duplicate opened branch indices rejected
    {
        OTSCandidate dup = ots_res.best_candidate;
        dup.opened_branches = {3, 3}; // duplicate
        auto rep1 = oracle_v4::verify_ots(ots_res.base_opf_grid, ots_res.base_opf_sol, dup);

        OTSCandidate oob = ots_res.best_candidate;
        oob.opened_branches = {999}; // out of bounds
        auto rep2 = oracle_v4::verify_ots(ots_res.base_opf_grid, ots_res.base_opf_sol, oob);

        check(!rep1.all_ok && !rep1.valid_inputs && !rep2.all_ok && !rep2.valid_inputs,
              "T16: Duplicate and out-of-bounds opened branch indices rejected");
    }

    std::cout << "=== v4 Oracle Tests Summary: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return (g_failed == 0) ? 0 : 1;
}
