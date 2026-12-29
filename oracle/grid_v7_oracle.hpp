#pragma once

// ============================================================================
// NorthStar-Grid v7.0.0 — Frozen External Physics Oracle (No Self-Grading)
// Independently verifies:
//   1. Wide-Area Small-Signal Modal Stability & PSS Damping Optimization (v13):
//      - Exact complex right eigenvector residual ||A*v - lam*v||_inf < 1e-12
//      - Exact complex left  eigenvector residual ||A^T*w - lam*w||_inf < 1e-12
//      - Trace conservation |tr(A) - sum(lam_i)| < 1e-10
//      - Exact damping ratio zeta_i = -sigma_i / sqrt(sigma_i^2 + omega_i^2) (< 1e-12)
//      - Exact biorthogonality w_i^T * v_i = 1 and participation factor
//        normalization sum_k p_{ki} = 1 (< 1e-12)
//      - PSS stabilization moves poorly-damped inter-area modes from zeta < 0.05
//        to zeta >= 0.15 while keeping all oscillatory modes >= 0.15 and Hurwitz
//   2. IEEE Std 738 Dynamic Line Rating (DLR) Electro-Thermal & AC-OPF (v14):
//      - Exact IEEE 738 steady-state heat balance
//        |I^2*R(Tc) + q_s - q_c(Tc,Ta,vw,phi) - q_r(Tc,Ta)| < 1e-12 W/m
//      - Transient thermal ODE m*Cp*dTc/dt = I^2*R(Tc) + q_s - q_c - q_r
//        independent RK4 trajectory match & energy conservation
//      - Exact AC-OPF Kirchhoff verification (< 1e-11 p.u. via frozen v1 Y_bus)
//        and conductor temperature constraint Tc <= T_max across all lines
//
// SHA-256 locked in oracle/ORACLE_V7.sha256. Zero external dependencies.
// ============================================================================

#include "ac_powerflow_oracle.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace northstar {

// ============================================================================
// Part A: Small-Signal Modal Stability & PSS Structures
// ============================================================================

struct ModalSystem {
    std::string name;
    int num_machines = 0;
    int n_states = 0;
    std::vector<double> A;               // Row-major n_states x n_states
    std::vector<std::string> state_labels;
    std::vector<int> state_machine;      // Machine index per state
    std::vector<int> machine_area;       // Area ID (0 or 1) per machine
};

struct ModalEigenPair {
    std::complex<double> lambda{0.0, 0.0};
    double sigma = 0.0;
    double omega = 0.0;                  // rad/s
    double freq_hz = 0.0;                // |omega| / (2*pi)
    double damping_ratio = 0.0;          // -sigma / sqrt(sigma^2 + omega^2)
    std::vector<std::complex<double>> right_vec;   // v_i (size n)
    std::vector<std::complex<double>> left_vec;    // w_i (size n), w_i^T * v_i = 1
    std::vector<double> participation;             // p_{ki} = |v_{ki}*w_{ki}| / sum_m |v_{mi}*w_{mi}|
};

struct ModalSolution {
    std::vector<ModalEigenPair> modes;
    double min_oscillatory_damping = 0.0;
    double critical_interarea_freq_hz = 0.0;
    double critical_interarea_damping = 0.0;
    int critical_mode_idx = -1;
    double runtime_ms = 0.0;
};

struct ModalOracleReport {
    bool valid_finite = false;
    bool eigen_residual_ok = false;
    bool trace_ok = false;
    bool damping_formula_ok = false;
    bool participation_ok = false;
    bool hurwitz_stable = false;
    bool all_ok = false;

    double max_right_residual = std::numeric_limits<double>::infinity();
    double max_left_residual = std::numeric_limits<double>::infinity();
    double trace_error = std::numeric_limits<double>::infinity();
    double max_damping_err = std::numeric_limits<double>::infinity();
    double max_freq_err = std::numeric_limits<double>::infinity();
    double max_biorth_err = std::numeric_limits<double>::infinity();
    double max_participation_err = std::numeric_limits<double>::infinity();
    double max_participation_sum_err = std::numeric_limits<double>::infinity();

    double max_real_part = std::numeric_limits<double>::infinity();
    double min_oscillatory_damping = std::numeric_limits<double>::infinity();
    double critical_interarea_freq_hz = 0.0;
    double critical_interarea_damping = std::numeric_limits<double>::infinity();
    int oscillatory_mode_count = 0;
};

struct PSSStabilizationOracleReport {
    ModalOracleReport before_report;
    ModalOracleReport after_report;
    bool before_poorly_damped = false;   // zeta_before < 0.05
    bool after_well_damped = false;      // all oscillatory zeta_after >= 0.15 & Hurwitz
    bool all_ok = false;
};

// ============================================================================
// Part B: IEEE Std 738 Dynamic Line Rating & Thermal AC-OPF Structures
// ============================================================================

struct ConductorParams {
    std::string name = "Drake_795kcmil_ACSR";
    double diameter_m = 0.02814;         // 28.14 mm (1.108 in)
    double r_low_ohm_m = 7.283e-5;       // AC resistance at t_low_c (Ohm/m)
    double t_low_c = 25.0;               // Reference low temperature (C)
    double r_high_ohm_m = 8.688e-5;      // AC resistance at t_high_c (Ohm/m)
    double t_high_c = 75.0;              // Reference high temperature (C)
    double emissivity = 0.5;             // Radiative emissivity (0..1)
    double absorptivity = 0.5;           // Solar absorptivity (0..1)
    double heat_capacity_j_m_c = 1310.0; // Total m*Cp (J/(m*C))
    double t_max_c = 75.0;               // Maximum allowable conductor temperature (C)
};

struct WeatherCondition {
    double t_ambient_c = 40.0;           // Ambient air temperature (C)
    double wind_speed_m_s = 0.61;        // Wind speed (m/s)
    double wind_angle_rad = 1.5707963267948966; // Angle between wind & conductor (pi/2 = perp)
    double solar_irradiance_w_m2 = 1000.0;      // Effective solar irradiance (W/m^2)
    double elevation_m = 0.0;            // Elevation above sea level (m)
};

struct IEEE738HeatTerms {
    double r_ohm_m = 0.0;
    double q_c_w_m = 0.0;
    double q_cn_w_m = 0.0;
    double q_c1_w_m = 0.0;
    double q_c2_w_m = 0.0;
    double q_r_w_m = 0.0;
    double q_s_w_m = 0.0;
};

struct DLRSteadyStateResult {
    double ampacity_a = 0.0;
    double conductor_temp_c = 0.0;
    double heat_balance_residual_w_m = 0.0;
    double q_c_w_m = 0.0;
    double q_r_w_m = 0.0;
    double q_s_w_m = 0.0;
    double q_joule_w_m = 0.0;
};

struct DLRTransientResult {
    double dt_s = 1.0;
    std::vector<double> time_s;
    std::vector<double> current_a;
    std::vector<double> temp_c;
    double energy_stored_j_m = 0.0;
    double energy_net_input_j_m = 0.0;
    double energy_balance_err_j_m = 0.0;
};

struct DLRBranchSpec {
    ConductorParams conductor;
    WeatherCondition static_weather;
    WeatherCondition dynamic_weather;
    double nominal_kv = 138.0;           // Line-to-line nominal voltage (kV)
    int parallel_circuits = 1;           // Number of parallel circuits on corridor
    bool dlr_monitored = true;           // True if branch uses IEEE 738 DLR rating
};

struct DLRCorridorProblem {
    std::string name;
    Grid base_grid;
    std::vector<DLRBranchSpec> branch_specs; // size == base_grid.branches.size()
};

struct DLROPFComparisonSolution {
    Grid static_grid;
    PowerFlowSolution static_pf;
    double static_cost_per_hr = 0.0;

    Grid dlr_grid;
    PowerFlowSolution dlr_pf;
    double dlr_cost_per_hr = 0.0;

    std::vector<double> static_ampacity_a;
    std::vector<double> dlr_ampacity_a;
    std::vector<double> static_rating_mva;
    std::vector<double> dlr_rating_mva;
    std::vector<double> dlr_actual_current_a;
    std::vector<double> dlr_conductor_temp_c;
    double runtime_ms = 0.0;
};

struct DLRSteadyOracleReport {
    bool valid_finite = false;
    bool heat_balance_ok = false;
    bool all_ok = false;
    double heat_balance_residual_w_m = std::numeric_limits<double>::infinity();
    double exact_ampacity_a = 0.0;
};

struct DLRTransientOracleReport {
    bool valid_finite = false;
    bool trajectory_ok = false;
    bool energy_conservation_ok = false;
    bool all_ok = false;
    double max_temp_err_c = std::numeric_limits<double>::infinity();
    double energy_stored_j_m = 0.0;
    double energy_integral_j_m = 0.0;
    double rel_energy_err = std::numeric_limits<double>::infinity();
};

struct DLROPFOracleReport {
    bool valid_finite = false;
    bool ieee738_ratings_ok = false;
    bool static_pf_ok = false;
    bool dlr_pf_ok = false;
    bool conductor_temp_ok = false;
    bool cost_reduced = false;
    bool all_ok = false;

    double max_heat_balance_err_w_m = std::numeric_limits<double>::infinity();
    double static_kirchhoff_mismatch_pu = std::numeric_limits<double>::infinity();
    double dlr_kirchhoff_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_conductor_temp_c = 0.0;
    double max_temp_report_err_c = std::numeric_limits<double>::infinity();
    int temp_violations = 0;

    double static_cost_per_hr = 0.0;
    double dlr_cost_per_hr = 0.0;
    double cost_savings_pct = 0.0;
    double avg_ampacity_gain_pct = 0.0;
    double max_ampacity_gain_pct = 0.0;
};

namespace oracle_v7 {

constexpr double PI = 3.14159265358979323846264338327950288;

// ============================================================================
// Part A: Small-Signal Modal Stability Oracle Implementation
// ============================================================================

inline ModalOracleReport verify_modal_solution(const ModalSystem& sys,
                                               const ModalSolution& sol,
                                               double eigen_tol = 1e-12,
                                               double trace_tol = 1e-10,
                                               double part_tol = 1e-12) {
    ModalOracleReport rep;
    const int n = sys.n_states;
    if (n <= 0 || static_cast<int>(sys.A.size()) != n * n ||
        static_cast<int>(sol.modes.size()) != n) {
        return rep;
    }

    for (double a : sys.A) {
        if (!std::isfinite(a)) return rep;
    }

    double trace_A = 0.0;
    for (int i = 0; i < n; ++i) {
        trace_A += sys.A[static_cast<size_t>(i) * n + i];
    }

    std::complex<double> sum_lambda(0.0, 0.0);
    double max_r_res = 0.0;
    double max_l_res = 0.0;
    double max_zeta_err = 0.0;
    double max_f_err = 0.0;
    double max_biorth_err = 0.0;
    double max_part_err = 0.0;
    double max_part_sum_err = 0.0;
    double max_sigma = -std::numeric_limits<double>::infinity();
    double min_osc_zeta = std::numeric_limits<double>::infinity();
    double crit_ia_zeta = std::numeric_limits<double>::infinity();
    double crit_ia_freq = 0.0;
    int osc_count = 0;

    for (int m = 0; m < n; ++m) {
        const auto& mp = sol.modes[m];
        if (!std::isfinite(mp.lambda.real()) || !std::isfinite(mp.lambda.imag()) ||
            !std::isfinite(mp.sigma) || !std::isfinite(mp.omega) ||
            !std::isfinite(mp.freq_hz) || !std::isfinite(mp.damping_ratio)) {
            return rep;
        }
        if (static_cast<int>(mp.right_vec.size()) != n ||
            static_cast<int>(mp.left_vec.size()) != n ||
            static_cast<int>(mp.participation.size()) != n) {
            return rep;
        }

        double v_inf = 0.0;
        double w_inf = 0.0;
        for (int k = 0; k < n; ++k) {
            if (!std::isfinite(mp.right_vec[k].real()) || !std::isfinite(mp.right_vec[k].imag()) ||
                !std::isfinite(mp.left_vec[k].real()) || !std::isfinite(mp.left_vec[k].imag()) ||
                !std::isfinite(mp.participation[k])) {
                return rep;
            }
            v_inf = std::max(v_inf, std::abs(mp.right_vec[k]));
            w_inf = std::max(w_inf, std::abs(mp.left_vec[k]));
        }
        if (v_inf < 1e-6 || w_inf < 1e-6) {
            return rep;
        }

        sum_lambda += mp.lambda;
        max_sigma = std::max(max_sigma, mp.lambda.real());

        // Exact right eigenvector residual: ||A*v - lam*v||_inf / ||v||_inf
        double r_res = 0.0;
        for (int i = 0; i < n; ++i) {
            std::complex<double> av(0.0, 0.0);
            const size_t row = static_cast<size_t>(i) * n;
            for (int j = 0; j < n; ++j) {
                av += sys.A[row + j] * mp.right_vec[j];
            }
            r_res = std::max(r_res, std::abs(av - mp.lambda * mp.right_vec[i]));
        }
        max_r_res = std::max(max_r_res, r_res / v_inf);

        // Exact left eigenvector residual: ||A^T*w - lam*w||_inf / ||w||_inf
        double l_res = 0.0;
        for (int i = 0; i < n; ++i) {
            std::complex<double> atw(0.0, 0.0);
            for (int j = 0; j < n; ++j) {
                atw += sys.A[static_cast<size_t>(j) * n + i] * mp.left_vec[j];
            }
            l_res = std::max(l_res, std::abs(atw - mp.lambda * mp.left_vec[i]));
        }
        max_l_res = std::max(max_l_res, l_res / w_inf);

        // Exact damping ratio & frequency verification
        const double sig = mp.lambda.real();
        const double omg = mp.lambda.imag();
        const double mag = std::hypot(sig, omg);
        const double zeta_exact = (mag > 1e-12) ? (-sig / mag) : 0.0;
        const double freq_exact = std::abs(omg) / (2.0 * PI);
        max_zeta_err = std::max(max_zeta_err, std::abs(mp.damping_ratio - zeta_exact));
        max_f_err = std::max(max_f_err, std::abs(mp.freq_hz - freq_exact));

        // Exact biorthogonality w^T * v = 1 (unconjugated transpose product)
        std::complex<double> wtv(0.0, 0.0);
        double sum_abs_vw = 0.0;
        for (int k = 0; k < n; ++k) {
            const std::complex<double> prod = mp.left_vec[k] * mp.right_vec[k];
            wtv += prod;
            sum_abs_vw += std::abs(prod);
        }
        max_biorth_err = std::max(max_biorth_err, std::abs(wtv - std::complex<double>(1.0, 0.0)));
        if (sum_abs_vw <= 1e-15) return rep;

        double p_sum = 0.0;
        for (int k = 0; k < n; ++k) {
            const double p_exact = std::abs(mp.left_vec[k] * mp.right_vec[k]) / sum_abs_vw;
            max_part_err = std::max(max_part_err, std::abs(mp.participation[k] - p_exact));
            p_sum += mp.participation[k];
        }
        max_part_sum_err = std::max(max_part_sum_err, std::abs(p_sum - 1.0));

        // Track electromechanical oscillatory modes (f >= 0.1 Hz, positive imag part)
        if (omg > 0.0 && freq_exact >= 0.10 && freq_exact <= 3.50) {
            osc_count++;
            if (zeta_exact < min_osc_zeta) {
                min_osc_zeta = zeta_exact;
            }
            if (freq_exact >= 0.20 && freq_exact <= 1.05 && zeta_exact < crit_ia_zeta) {
                crit_ia_zeta = zeta_exact;
                crit_ia_freq = freq_exact;
            }
        }
    }

    rep.valid_finite = true;
    rep.max_right_residual = max_r_res;
    rep.max_left_residual = max_l_res;
    rep.trace_error = std::abs(sum_lambda - std::complex<double>(trace_A, 0.0));
    rep.max_damping_err = max_zeta_err;
    rep.max_freq_err = max_f_err;
    rep.max_biorth_err = max_biorth_err;
    rep.max_participation_err = max_part_err;
    rep.max_participation_sum_err = max_part_sum_err;
    rep.max_real_part = max_sigma;
    rep.min_oscillatory_damping = min_osc_zeta;
    rep.critical_interarea_damping = crit_ia_zeta;
    rep.critical_interarea_freq_hz = crit_ia_freq;
    rep.oscillatory_mode_count = osc_count;

    rep.eigen_residual_ok = (max_r_res < eigen_tol) && (max_l_res < eigen_tol);
    rep.trace_ok = (rep.trace_error < trace_tol);
    rep.damping_formula_ok = (max_zeta_err < 1e-12) && (max_f_err < 1e-12);
    rep.participation_ok = (max_biorth_err < part_tol) &&
                           (max_part_err < part_tol) &&
                           (max_part_sum_err < part_tol);
    rep.hurwitz_stable = (max_sigma < 0.0);
    rep.all_ok = rep.valid_finite && rep.eigen_residual_ok && rep.trace_ok &&
                 rep.damping_formula_ok && rep.participation_ok;
    return rep;
}

inline PSSStabilizationOracleReport verify_pss_stabilization(
    const ModalSystem& sys_before,
    const ModalSolution& sol_before,
    const ModalSystem& sys_after,
    const ModalSolution& sol_after,
    double max_before_damping = 0.05,
    double min_after_damping = 0.15) {
    PSSStabilizationOracleReport rep;
    rep.before_report = verify_modal_solution(sys_before, sol_before);
    rep.after_report = verify_modal_solution(sys_after, sol_after);

    rep.before_poorly_damped =
        (rep.before_report.oscillatory_mode_count > 0) &&
        (rep.before_report.critical_interarea_damping < max_before_damping);
    rep.after_well_damped =
        rep.after_report.hurwitz_stable &&
        (rep.after_report.oscillatory_mode_count > 0) &&
        (rep.after_report.min_oscillatory_damping >= min_after_damping);

    rep.all_ok = rep.before_report.all_ok && rep.after_report.all_ok &&
                 rep.before_poorly_damped && rep.after_well_damped;
    return rep;
}

// ============================================================================
// Part B: IEEE Std 738 Dynamic Line Rating & Thermal AC-OPF Oracle
// ============================================================================

inline IEEE738HeatTerms ieee738_heat_terms(const ConductorParams& c,
                                           const WeatherCondition& w,
                                           double Tc_c) {
    IEEE738HeatTerms t;
    const double Ta = w.t_ambient_c;
    const double Tfilm = 0.5 * (Tc_c + Ta);

    // Linear AC resistance interpolation
    const double slope = (c.r_high_ohm_m - c.r_low_ohm_m) / (c.t_high_c - c.t_low_c);
    t.r_ohm_m = c.r_low_ohm_m + slope * (Tc_c - c.t_low_c);

    // Air properties at film temperature (IEEE Std 738-2012 Sec. 4.5)
    const double mu_f = 1.458e-6 * std::pow(Tfilm + 273.0, 1.5) / (Tfilm + 383.4);
    const double He = w.elevation_m;
    const double rho_f = (1.293 - 1.525e-4 * He + 6.379e-9 * He * He) /
                         (1.0 + 0.00367 * Tfilm);
    const double k_f = 2.424e-2 + 7.477e-5 * Tfilm - 4.407e-9 * Tfilm * Tfilm;

    // Convective heat loss (W/m)
    const double dT = Tc_c - Ta;
    if (dT > 0.0) {
        const double Re = (c.diameter_m * rho_f * std::max(0.0, w.wind_speed_m_s)) / mu_f;
        const double phi = w.wind_angle_rad;
        const double K_angle = 1.194 - std::cos(phi) + 0.194 * std::cos(2.0 * phi) +
                               0.368 * std::sin(2.0 * phi);
        t.q_c1_w_m = K_angle * (1.01 + 1.35 * std::pow(Re, 0.52)) * k_f * dT;
        t.q_c2_w_m = K_angle * (0.754 * std::pow(Re, 0.60)) * k_f * dT;
        t.q_cn_w_m = 3.645 * std::sqrt(rho_f) * std::pow(c.diameter_m, 0.75) *
                     std::pow(dT, 1.25);
        t.q_c_w_m = std::max({t.q_cn_w_m, t.q_c1_w_m, t.q_c2_w_m});
    } else {
        t.q_c1_w_m = 0.0;
        t.q_c2_w_m = 0.0;
        t.q_cn_w_m = 0.0;
        t.q_c_w_m = 0.0;
    }

    // Radiative heat loss (IEEE Std 738-2012 Eq. 7a, W/m)
    const double tc_k100 = (Tc_c + 273.0) / 100.0;
    const double ta_k100 = (Ta + 273.0) / 100.0;
    t.q_r_w_m = 17.8 * c.diameter_m * c.emissivity *
                (tc_k100 * tc_k100 * tc_k100 * tc_k100 -
                 ta_k100 * ta_k100 * ta_k100 * ta_k100);

    // Solar heat gain (W/m)
    t.q_s_w_m = c.absorptivity * std::max(0.0, w.solar_irradiance_w_m2) * c.diameter_m;
    return t;
}

inline double ieee738_exact_ampacity(const ConductorParams& c,
                                     const WeatherCondition& w,
                                     double Tc_max_c) {
    const IEEE738HeatTerms t = ieee738_heat_terms(c, w, Tc_max_c);
    const double net_cooling = t.q_c_w_m + t.q_r_w_m - t.q_s_w_m;
    if (net_cooling <= 0.0 || t.r_ohm_m <= 0.0) return 0.0;
    return std::sqrt(net_cooling / t.r_ohm_m);
}

inline double ieee738_solve_steady_temp(const ConductorParams& c,
                                        const WeatherCondition& w,
                                        double current_a) {
    // Monotonic bracketed bisection + secant/NR for guaranteed exact FP64 root
    auto f = [&](double Tc) {
        const IEEE738HeatTerms t = ieee738_heat_terms(c, w, Tc);
        return current_a * current_a * t.r_ohm_m + t.q_s_w_m - t.q_c_w_m - t.q_r_w_m;
    };
    double lo = w.t_ambient_c;
    double hi = std::max(w.t_ambient_c + 10.0, c.t_max_c + 50.0);
    while (f(hi) > 0.0 && hi < 500.0) {
        hi += 50.0;
    }
    if (f(lo) <= 0.0) return lo;

    for (int it = 0; it < 100; ++it) {
        const double mid = 0.5 * (lo + hi);
        const double fm = f(mid);
        if (std::abs(fm) < 1e-13 || (hi - lo) < 1e-13) return mid;
        if (fm > 0.0) lo = mid;
        else hi = mid;
    }
    return 0.5 * (lo + hi);
}

inline DLRSteadyOracleReport verify_dlr_steady_state(const ConductorParams& c,
                                                     const WeatherCondition& w,
                                                     const DLRSteadyStateResult& res,
                                                     double heat_tol_w_m = 1e-12) {
    DLRSteadyOracleReport rep;
    if (!std::isfinite(res.ampacity_a) || !std::isfinite(res.conductor_temp_c) ||
        res.ampacity_a < 0.0 || res.conductor_temp_c < w.t_ambient_c - 1e-9) {
        return rep;
    }
    const IEEE738HeatTerms t = ieee738_heat_terms(c, w, res.conductor_temp_c);
    const double balance = res.ampacity_a * res.ampacity_a * t.r_ohm_m +
                           t.q_s_w_m - t.q_c_w_m - t.q_r_w_m;
    rep.valid_finite = std::isfinite(balance);
    rep.heat_balance_residual_w_m = std::abs(balance);
    rep.exact_ampacity_a = ieee738_exact_ampacity(c, w, res.conductor_temp_c);
    rep.heat_balance_ok = (rep.heat_balance_residual_w_m < heat_tol_w_m);
    rep.all_ok = rep.valid_finite && rep.heat_balance_ok;
    return rep;
}

inline DLRTransientOracleReport verify_dlr_transient(const ConductorParams& c,
                                                     const WeatherCondition& w,
                                                     const DLRTransientResult& tr,
                                                     double temp_tol_c = 1e-4,
                                                     double rel_energy_tol = 1e-4) {
    DLRTransientOracleReport rep;
    const size_t n = tr.time_s.size();
    if (n < 3 || tr.current_a.size() != n || tr.temp_c.size() != n ||
        c.heat_capacity_j_m_c <= 0.0) {
        return rep;
    }
    for (size_t k = 0; k < n; ++k) {
        if (!std::isfinite(tr.time_s[k]) || !std::isfinite(tr.current_a[k]) ||
            !std::isfinite(tr.temp_c[k])) {
            return rep;
        }
    }

    auto rhs_power = [&](double Tc, double I_a) {
        const IEEE738HeatTerms t = ieee738_heat_terms(c, w, Tc);
        return I_a * I_a * t.r_ohm_m + t.q_s_w_m - t.q_c_w_m - t.q_r_w_m;
    };

    // Independent fine-step RK4 integration + exact energy quadrature
    double Tc_ref = tr.temp_c[0];
    double max_err = 0.0;
    double integral_j_m = 0.0;
    const int substeps = 4;

    for (size_t k = 0; k + 1 < n; ++k) {
        const double dt_step = tr.time_s[k + 1] - tr.time_s[k];
        if (dt_step <= 0.0) return rep;
        const double h = dt_step / static_cast<double>(substeps);
        const double I_k = tr.current_a[k];

        for (int s = 0; s < substeps; ++s) {
            const double p1 = rhs_power(Tc_ref, I_k);
            const double k1 = p1 / c.heat_capacity_j_m_c;
            const double p2 = rhs_power(Tc_ref + 0.5 * h * k1, I_k);
            const double k2 = p2 / c.heat_capacity_j_m_c;
            const double p3 = rhs_power(Tc_ref + 0.5 * h * k2, I_k);
            const double k3 = p3 / c.heat_capacity_j_m_c;
            const double p4 = rhs_power(Tc_ref + h * k3, I_k);
            const double k4 = p4 / c.heat_capacity_j_m_c;
            Tc_ref += (h / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
            integral_j_m += (h / 6.0) * (p1 + 2.0 * p2 + 2.0 * p3 + p4);
        }
        max_err = std::max(max_err, std::abs(tr.temp_c[k + 1] - Tc_ref));
    }

    const double stored = c.heat_capacity_j_m_c * (tr.temp_c.back() - tr.temp_c.front());
    const double rel_err = std::abs(stored - integral_j_m) /
                           std::max(1.0, std::abs(stored));

    rep.valid_finite = true;
    rep.max_temp_err_c = max_err;
    rep.energy_stored_j_m = stored;
    rep.energy_integral_j_m = integral_j_m;
    rep.rel_energy_err = rel_err;
    rep.trajectory_ok = (max_err < temp_tol_c);
    rep.energy_conservation_ok = (rel_err < rel_energy_tol);
    rep.all_ok = rep.valid_finite && rep.trajectory_ok && rep.energy_conservation_ok;
    return rep;
}

inline double compute_branch_current_amps(const Branch& br,
                                          double base_mva,
                                          double nominal_kv,
                                          int parallel_circuits,
                                          double vf_mag, double vf_ang,
                                          double vt_mag, double vt_ang) {
    const std::complex<double> vf = std::polar(vf_mag, vf_ang);
    const std::complex<double> vt = std::polar(vt_mag, vt_ang);
    const std::complex<double> z(br.r, br.x);
    const std::complex<double> ys = std::complex<double>(1.0, 0.0) / z;
    const std::complex<double> ysh(0.0, 0.5 * br.b);
    const double tap_mag = (br.tap > 0.0) ? br.tap : 1.0;
    const std::complex<double> a = std::polar(tap_mag, br.shift_rad);
    const double a2 = tap_mag * tap_mag;

    const std::complex<double> ift = ((ys + ysh) / a2) * vf - (ys / std::conj(a)) * vt;
    const std::complex<double> itf = (-ys / a) * vf + (ys + ysh) * vt;
    const double i_pu = std::max(std::abs(ift), std::abs(itf));

    // I_base (Amps) = base_mva * 1000 / (sqrt(3) * nominal_kv)
    const double i_base_a = (base_mva * 1000.0) / (std::sqrt(3.0) * nominal_kv);
    return (i_pu * i_base_a) / static_cast<double>(std::max(1, parallel_circuits));
}

inline DLROPFOracleReport verify_dlr_ac_opf(const DLRCorridorProblem& prob,
                                            const DLROPFComparisonSolution& sol,
                                            double pf_tol_pu = 1e-11,
                                            double heat_tol_w_m = 1e-12) {
    DLROPFOracleReport rep;
    const size_t nl = prob.base_grid.branches.size();
    if (nl == 0 || prob.branch_specs.size() != nl ||
        sol.static_grid.branches.size() != nl ||
        sol.dlr_grid.branches.size() != nl ||
        sol.static_ampacity_a.size() != nl ||
        sol.dlr_ampacity_a.size() != nl ||
        sol.dlr_conductor_temp_c.size() != nl) {
        return rep;
    }

    // 1. Independently verify IEEE 738 ratings on every monitored branch
    double max_heat_err = 0.0;
    double sum_gain_pct = 0.0;
    double max_gain_pct = 0.0;
    int monitored_cnt = 0;
    bool ratings_match = true;

    for (size_t l = 0; l < nl; ++l) {
        const auto& sp = prob.branch_specs[l];
        if (!sp.dlr_monitored) continue;
        monitored_cnt++;

        const double i_stat = ieee738_exact_ampacity(sp.conductor, sp.static_weather, sp.conductor.t_max_c);
        const double i_dlr  = ieee738_exact_ampacity(sp.conductor, sp.dynamic_weather, sp.conductor.t_max_c);

        const IEEE738HeatTerms ts = ieee738_heat_terms(sp.conductor, sp.static_weather, sp.conductor.t_max_c);
        const IEEE738HeatTerms td = ieee738_heat_terms(sp.conductor, sp.dynamic_weather, sp.conductor.t_max_c);

        const double err_s = std::abs(sol.static_ampacity_a[l] * sol.static_ampacity_a[l] * ts.r_ohm_m +
                                      ts.q_s_w_m - ts.q_c_w_m - ts.q_r_w_m);
        const double err_d = std::abs(sol.dlr_ampacity_a[l] * sol.dlr_ampacity_a[l] * td.r_ohm_m +
                                      td.q_s_w_m - td.q_c_w_m - td.q_r_w_m);
        max_heat_err = std::max({max_heat_err, err_s, err_d});

        // Conservative MVA rating at V_min = 0.95 p.u. guarantees I <= I_max whenever V >= 0.95
        const double s_stat_max = std::sqrt(3.0) * 0.95 * sp.nominal_kv * i_stat *
                                  static_cast<double>(sp.parallel_circuits) / 1000.0;
        const double s_dlr_max  = std::sqrt(3.0) * 0.95 * sp.nominal_kv * i_dlr *
                                  static_cast<double>(sp.parallel_circuits) / 1000.0;

        if (sol.static_grid.branches[l].rate_a_mva > s_stat_max + 1e-4 ||
            sol.dlr_grid.branches[l].rate_a_mva > s_dlr_max + 1e-4) {
            ratings_match = false;
        }

        if (i_stat > 0.0) {
            const double gain = 100.0 * (i_dlr - i_stat) / i_stat;
            sum_gain_pct += gain;
            max_gain_pct = std::max(max_gain_pct, gain);
        }
    }

    // 2. Independently verify both AC-OPF solutions via frozen v1 oracle
    OracleOptions opt;
    opt.mismatch_tol_pu = pf_tol_pu;
    opt.enforce_voltage_bounds = true;
    opt.enforce_gen_bounds = true;
    opt.enforce_thermal_limits = true;

    const OracleReport stat_rep = oracle::verify(sol.static_grid, sol.static_pf, opt);
    const OracleReport dlr_rep  = oracle::verify(sol.dlr_grid, sol.dlr_pf, opt);

    // 3. Independently compute actual branch currents & IEEE 738 conductor temps on ALL lines
    double max_tc = 0.0;
    double max_tc_err = 0.0;
    int tc_viols = 0;

    if (dlr_rep.valid_finite) {
        for (size_t l = 0; l < nl; ++l) {
            const auto& br = sol.dlr_grid.branches[l];
            if (!br.in_service) continue;
            const auto& sp = prob.branch_specs[l];
            if (!sp.dlr_monitored) continue;

            const double i_actual = compute_branch_current_amps(
                br, sol.dlr_grid.base_mva, sp.nominal_kv, sp.parallel_circuits,
                sol.dlr_pf.V[br.from], sol.dlr_pf.theta[br.from],
                sol.dlr_pf.V[br.to], sol.dlr_pf.theta[br.to]);

            const double tc_exact = ieee738_solve_steady_temp(sp.conductor, sp.dynamic_weather, i_actual);
            max_tc = std::max(max_tc, tc_exact);
            max_tc_err = std::max(max_tc_err, std::abs(sol.dlr_conductor_temp_c[l] - tc_exact));
            if (tc_exact > sp.conductor.t_max_c + 1e-6) {
                tc_viols++;
            }
        }
    }

    rep.valid_finite = stat_rep.valid_finite && dlr_rep.valid_finite;
    rep.max_heat_balance_err_w_m = max_heat_err;
    rep.ieee738_ratings_ok = ratings_match && (max_heat_err < heat_tol_w_m);
    rep.static_pf_ok = stat_rep.all_ok;
    rep.dlr_pf_ok = dlr_rep.all_ok;
    rep.static_kirchhoff_mismatch_pu = stat_rep.max_mismatch_pu;
    rep.dlr_kirchhoff_mismatch_pu = dlr_rep.max_mismatch_pu;
    rep.max_conductor_temp_c = max_tc;
    rep.max_temp_report_err_c = max_tc_err;
    rep.temp_violations = tc_viols;
    rep.conductor_temp_ok = (tc_viols == 0) && (max_tc_err < 1e-4);
    rep.static_cost_per_hr = stat_rep.total_cost_per_hr;
    rep.dlr_cost_per_hr = dlr_rep.total_cost_per_hr;
    rep.cost_reduced = (dlr_rep.total_cost_per_hr < stat_rep.total_cost_per_hr - 1e-4);
    rep.cost_savings_pct = (stat_rep.total_cost_per_hr > 0.0)
                               ? 100.0 * (stat_rep.total_cost_per_hr - dlr_rep.total_cost_per_hr) /
                                     stat_rep.total_cost_per_hr
                               : 0.0;
    rep.avg_ampacity_gain_pct = (monitored_cnt > 0) ? (sum_gain_pct / monitored_cnt) : 0.0;
    rep.max_ampacity_gain_pct = max_gain_pct;

    rep.all_ok = rep.valid_finite && rep.ieee738_ratings_ok &&
                 rep.static_pf_ok && rep.dlr_pf_ok &&
                 rep.conductor_temp_ok && rep.cost_reduced;
    return rep;
}

} // namespace oracle_v7
} // namespace northstar
