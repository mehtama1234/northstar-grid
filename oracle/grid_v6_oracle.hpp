#pragma once

// ============================================================================
// NorthStar-Grid v6.0.0 — Frozen External Hybrid VSC-HVDC & Three-Phase
//                         Unbalanced Distribution Feeder Physics Oracle
// Independent verifier for:
//   1. Hybrid AC / Multi-Terminal VSC-HVDC Power Flow:
//      - Independently builds exact AC dense Y_bus via frozen v1 oracle
//      - Verifies exact AC bus Kirchhoff mismatch (< 1e-10 p.u.)
//      - Independently builds exact DC conductance matrix G_dc and verifies
//        DC nodal Kirchhoff mismatch ||P_dc - V_dc * (G_dc * V_dc)||_inf < 1e-11 p.u.
//      - Verifies exact VSC converter quadratic loss model and active-power
//        conservation |P_ac_conv + P_dc_conv + P_loss_conv| < 1e-11 p.u.
//      - Verifies converter MVA ratings sqrt(P^2 + Q^2) <= S_conv_max
//      - Verifies DC bus voltage bounds [0.95, 1.05] p.u. & AC voltage bounds
//   2. Three-Phase Unbalanced Distribution Feeder:
//      - Independently inverts every 3x3 mutually-coupled complex line
//        impedance matrix Z_abc and computes exact 3-phase nodal currents
//      - Verifies exact complex phase Kirchhoff power balance
//        ||S_calc - S_spec||_inf < 1e-10 p.u. on every non-slack node (a, b, c)
//      - Verifies phase voltage magnitude bounds [0.95, 1.05] p.u.
//      - Independently computes exact IEC Voltage Unbalance Factor
//        VUF = |V_neg| / |V_pos| * 100% via exact Fortescue symmetrical components
//
// SHA-256 locked in oracle/ORACLE_V6.sha256. Zero external dependencies.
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

// ----------------------------------------------------------------------------
// 1. Hybrid AC / Multi-Terminal VSC-HVDC Data Structures
// ----------------------------------------------------------------------------

struct DCBus {
    int id = 0;                // 0-based DC bus index
    bool is_slack = false;     // True if DC voltage-controlling slack bus
    double v_dc_set_pu = 1.0;  // DC voltage setpoint if slack (p.u.)
    double v_dc_min_pu = 0.95; // Lower DC voltage bound (p.u.)
    double v_dc_max_pu = 1.05; // Upper DC voltage bound (p.u.)
    double p_dc_ext_mw = 0.0;  // Direct external DC injection into DC bus (MW)
};

struct DCBranch {
    int from = 0;              // 0-based DC from bus
    int to = 0;                // 0-based DC to bus
    double r_pu = 0.01;        // DC cable resistance (p.u. on base_mva, V_dc_base)
    double p_max_mw = 0.0;     // Thermal power limit (MW, 0 => unconstrained)
    bool in_service = true;
};

struct VSCConverter {
    int id = 0;                // 0-based converter index
    std::string name;
    int ac_bus = 0;            // 0-based AC bus index in ac_grid
    int dc_bus = 0;            // 0-based DC bus index in dc_buses
    double s_max_mva = 200.0;  // Converter apparent power MVA rating
    double a_loss_pu = 0.004;  // Constant no-load loss coefficient (p.u.)
    double b_loss_pu = 0.003;  // Linear current loss coefficient (p.u.)
    double c_loss_pu = 0.004;  // Quadratic current loss coefficient (p.u.)
    bool is_dc_slack = false;  // True if converter controls DC bus voltage
    double p_ac_set_mw = 0.0;  // Scheduled P injected INTO AC bus (MW; <0 = rectifier, >0 = inverter)
    double q_ac_set_mvar = 0.0;// Scheduled Q injected INTO AC bus (MVAr)
    bool in_service = true;
};

struct HVDCHybridSystem {
    std::string name;
    Grid ac_grid;
    double dc_kv_nominal = 500.0; // +/-500 kV bipolar HVDC rating
    std::vector<DCBus> dc_buses;
    std::vector<DCBranch> dc_branches;
    std::vector<VSCConverter> converters;
};

struct HVDCHybridSolution {
    PowerFlowSolution ac_sol;           // AC bus V, theta (size n_ac)
    std::vector<double> V_dc;           // DC bus voltages (p.u., size n_dc)
    std::vector<double> P_ac_conv_pu;   // Active power injected INTO AC bus by converter (p.u.)
    std::vector<double> Q_ac_conv_pu;   // Reactive power injected INTO AC bus by converter (p.u.)
    std::vector<double> P_dc_conv_pu;   // Active power injected INTO DC bus by converter (p.u.)
    std::vector<double> P_loss_conv_pu; // Converter active power loss >= 0 (p.u.)
    bool converged = false;
    int iterations = 0;
    double runtime_ms = 0.0;
};

struct HVDCOracleOptions {
    double ac_mismatch_tol_pu = 1e-10;
    double dc_mismatch_tol_pu = 1e-11;
    double conv_loss_tol_pu = 1e-11;
    double v_dc_tol_pu = 1e-6;
    double v_ac_tol_pu = 1e-6;
    double s_conv_tol_mva = 1e-4;
    double slack_v_tol_pu = 1e-9;
    bool enforce_ac_voltage_bounds = true;
};

struct HVDCOracleReport {
    bool valid_inputs = false;
    bool ac_kirchhoff_ok = false;
    bool ac_voltage_ok = false;
    bool dc_kirchhoff_ok = false;
    bool dc_voltage_ok = false;
    bool converter_balance_ok = false;
    bool converter_mva_ok = false;
    bool all_ok = false;

    double max_ac_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_dc_mismatch_pu = std::numeric_limits<double>::infinity();
    double max_conv_balance_err_pu = std::numeric_limits<double>::infinity();
    double max_conv_loss_model_err_pu = std::numeric_limits<double>::infinity();

    double min_v_dc_pu = std::numeric_limits<double>::infinity();
    double max_v_dc_pu = 0.0;
    int dc_voltage_violations = 0;

    double min_v_ac_pu = std::numeric_limits<double>::infinity();
    double max_v_ac_pu = 0.0;
    int ac_voltage_violations = 0;

    double max_conv_loading_pct = 0.0;
    int conv_mva_violations = 0;

    double total_dc_loss_mw = 0.0;
    double total_conv_loss_mw = 0.0;
    double total_ac_loss_mw = 0.0;
};

// ----------------------------------------------------------------------------
// 2. Three-Phase Unbalanced Distribution Feeder Data Structures
// ----------------------------------------------------------------------------

using Complex = std::complex<double>;

struct Vec3c {
    std::array<Complex, 3> v = {Complex(0.0, 0.0), Complex(0.0, 0.0), Complex(0.0, 0.0)};
    Complex& operator[](int i) { return v[static_cast<size_t>(i)]; }
    const Complex& operator[](int i) const { return v[static_cast<size_t>(i)]; }
};

struct Mat3c {
    std::array<std::array<Complex, 3>, 3> m{};
    std::array<Complex, 3>& operator[](int i) { return m[static_cast<size_t>(i)]; }
    const std::array<Complex, 3>& operator[](int i) const { return m[static_cast<size_t>(i)]; }
};

struct ThreePhaseNode {
    int id = 0;               // 0-based node index
    bool is_slack = false;    // True for substation slack node
    Vec3c s_load_pu;          // Constant-power load S = P + jQ (p.u. on base_mva_1ph) per phase a,b,c
    double v_min_pu = 0.95;   // Lower phase voltage bound (p.u.)
    double v_max_pu = 1.05;   // Upper phase voltage bound (p.u.)
};

struct ThreePhaseLine {
    int from = 0;             // 0-based upstream node
    int to = 0;               // 0-based downstream node
    Mat3c Z_abc;              // 3x3 mutually-coupled series impedance matrix (p.u.)
    bool in_service = true;
};

struct ThreePhaseFeeder {
    std::string name;
    double base_mva_1ph = 1.0; // Per-phase base MVA (1.0 MVA => 1000 kW per phase base)
    double v_slack_pu = 1.025; // Balanced substation slack voltage magnitude (p.u.)
    std::vector<ThreePhaseNode> nodes;
    std::vector<ThreePhaseLine> lines;
};

struct ThreePhaseSolution {
    std::vector<Vec3c> V;               // Complex phase voltages (V_a, V_b, V_c) at each node (p.u.)
    double reported_max_vuf_pct = 0.0;  // Solver-reported peak IEC VUF (%)
    int reported_worst_vuf_node = -1;   // Solver-reported node index of peak VUF
    double reported_total_loss_kw = 0.0;// Solver-reported total 3-phase active loss (kW)
    bool converged = false;
    int iterations = 0;
    double runtime_ms = 0.0;
};

struct ThreePhaseOracleOptions {
    double mismatch_tol_pu = 1e-10;
    double v_tol_pu = 1e-6;
    double slack_v_tol_pu = 1e-9;
    double vuf_report_tol_pct = 1e-5;
    double loss_report_tol_kw = 1e-3;
    double iec_vuf_limit_pct = 2.0;
    bool enforce_voltage_bounds = true;
    bool enforce_iec_vuf_limit = false; // Set true to require VUF <= 2.0% in all_ok
};

struct ThreePhaseOracleReport {
    bool valid_inputs = false;
    bool slack_ok = false;
    bool kirchhoff_ok = false;
    bool voltage_ok = false;
    bool vuf_reported_ok = false;
    bool vuf_iec_ok = false;
    bool loss_reported_ok = false;
    bool all_ok = false;

    double max_mismatch_pu = std::numeric_limits<double>::infinity();
    int worst_mismatch_node = -1;

    double min_v_pu = std::numeric_limits<double>::infinity();
    double max_v_pu = 0.0;
    int voltage_violations = 0;

    double max_vuf_pct_calc = 0.0;
    int worst_vuf_node_calc = -1;
    double vuf_report_err_pct = std::numeric_limits<double>::infinity();

    double total_load_kw_calc = 0.0;
    double total_loss_kw_calc = 0.0;
    double loss_report_err_kw = std::numeric_limits<double>::infinity();
};

namespace oracle_v6 {

namespace detail {

inline bool is_finite_complex(const Complex& c) {
    return std::isfinite(c.real()) && std::isfinite(c.imag());
}

// Exact analytical inverse of a 3x3 complex matrix
inline bool invert_mat3c(const Mat3c& A, Mat3c& inv) {
    const Complex a00 = A[0][0], a01 = A[0][1], a02 = A[0][2];
    const Complex a10 = A[1][0], a11 = A[1][1], a12 = A[1][2];
    const Complex a20 = A[2][0], a21 = A[2][1], a22 = A[2][2];

    const Complex c00 = a11 * a22 - a12 * a21;
    const Complex c01 = -(a10 * a22 - a12 * a20);
    const Complex c02 = a10 * a21 - a11 * a20;

    const Complex c10 = -(a01 * a22 - a02 * a21);
    const Complex c11 = a00 * a22 - a02 * a20;
    const Complex c12 = -(a00 * a21 - a01 * a20);

    const Complex c20 = a01 * a12 - a02 * a11;
    const Complex c21 = -(a00 * a12 - a02 * a10);
    const Complex c22 = a00 * a11 - a01 * a10;

    const Complex det = a00 * c00 + a01 * c01 + a02 * c02;
    if (!is_finite_complex(det) || std::abs(det) < 1e-18) return false;

    const Complex idet = Complex(1.0, 0.0) / det;
    inv[0][0] = c00 * idet; inv[0][1] = c10 * idet; inv[0][2] = c20 * idet;
    inv[1][0] = c01 * idet; inv[1][1] = c11 * idet; inv[1][2] = c21 * idet;
    inv[2][0] = c02 * idet; inv[2][1] = c12 * idet; inv[2][2] = c22 * idet;
    return true;
}

inline Vec3c mat3c_mul_vec3c(const Mat3c& M, const Vec3c& x) {
    Vec3c y;
    for (int r = 0; r < 3; ++r) {
        y[r] = M[r][0] * x[0] + M[r][1] * x[1] + M[r][2] * x[2];
    }
    return y;
}

// Exact Fortescue symmetrical components IEC VUF = |V_neg| / |V_pos| * 100%
inline double compute_fortescue_vuf_pct(const Vec3c& V) {
    static constexpr double kSqrt3Half = 0.86602540378443864676372317075294;
    const Complex a(-0.5, kSqrt3Half);       // exp(+j * 120 deg)
    const Complex a2(-0.5, -kSqrt3Half);     // exp(-j * 120 deg)
    const Complex v_pos = (V[0] + a * V[1] + a2 * V[2]) / 3.0;
    const Complex v_neg = (V[0] + a2 * V[1] + a * V[2]) / 3.0;
    const double mag_pos = std::abs(v_pos);
    if (!std::isfinite(mag_pos) || mag_pos < 1e-12) {
        return std::numeric_limits<double>::infinity();
    }
    return (std::abs(v_neg) / mag_pos) * 100.0;
}

inline Vec3c balanced_slack_voltage(double v_mag) {
    static constexpr double kSqrt3Half = 0.86602540378443864676372317075294;
    Vec3c vs;
    vs[0] = Complex(v_mag, 0.0);
    vs[1] = Complex(-0.5 * v_mag, -kSqrt3Half * v_mag); // -120 deg
    vs[2] = Complex(-0.5 * v_mag,  kSqrt3Half * v_mag); // +120 deg
    return vs;
}

} // namespace detail

// ----------------------------------------------------------------------------
// 1. Verify Hybrid AC / Multi-Terminal VSC-HVDC Power Flow
// ----------------------------------------------------------------------------
inline HVDCOracleReport verify_hvdc_hybrid(
    const HVDCHybridSystem& sys,
    const HVDCHybridSolution& sol,
    const HVDCOracleOptions& opts = HVDCOracleOptions{}) {

    HVDCOracleReport rep;
    const int n_ac = static_cast<int>(sys.ac_grid.buses.size());
    const int n_dc = static_cast<int>(sys.dc_buses.size());
    const int n_conv = static_cast<int>(sys.converters.size());
    const int n_gen = static_cast<int>(sys.ac_grid.gens.size());

    if (n_ac == 0 || n_dc == 0 || n_conv == 0 || sys.ac_grid.base_mva <= 0.0) {
        return rep;
    }
    if (static_cast<int>(sol.ac_sol.V.size()) != n_ac ||
        static_cast<int>(sol.ac_sol.theta.size()) != n_ac ||
        static_cast<int>(sol.V_dc.size()) != n_dc ||
        static_cast<int>(sol.P_ac_conv_pu.size()) != n_conv ||
        static_cast<int>(sol.Q_ac_conv_pu.size()) != n_conv ||
        static_cast<int>(sol.P_dc_conv_pu.size()) != n_conv ||
        static_cast<int>(sol.P_loss_conv_pu.size()) != n_conv) {
        return rep;
    }

    for (int i = 0; i < n_ac; ++i) {
        if (!std::isfinite(sol.ac_sol.V[i]) || !std::isfinite(sol.ac_sol.theta[i]) ||
            sol.ac_sol.V[i] <= 0.05) {
            return rep;
        }
    }
    for (int d = 0; d < n_dc; ++d) {
        if (!std::isfinite(sol.V_dc[d]) || sol.V_dc[d] <= 0.05) {
            return rep;
        }
    }
    for (int c = 0; c < n_conv; ++c) {
        const auto& cv = sys.converters[c];
        if (cv.ac_bus < 0 || cv.ac_bus >= n_ac || cv.dc_bus < 0 || cv.dc_bus >= n_dc) {
            return rep;
        }
        if (!std::isfinite(sol.P_ac_conv_pu[c]) || !std::isfinite(sol.Q_ac_conv_pu[c]) ||
            !std::isfinite(sol.P_dc_conv_pu[c]) || !std::isfinite(sol.P_loss_conv_pu[c])) {
            return rep;
        }
    }
    for (const auto& br : sys.dc_branches) {
        if (!br.in_service) continue;
        if (br.from < 0 || br.from >= n_dc || br.to < 0 || br.to >= n_dc ||
            !std::isfinite(br.r_pu) || br.r_pu <= 0.0) {
            return rep;
        }
    }
    rep.valid_inputs = true;

    const double base_mva = sys.ac_grid.base_mva;

    // 1. Independently build AC dense Y_bus via frozen v1 oracle & check AC Kirchhoff
    std::vector<double> G_ac, B_ac;
    oracle::build_ybus_dense(sys.ac_grid, G_ac, B_ac);

    std::vector<double> P_calc_ac(n_ac, 0.0), Q_calc_ac(n_ac, 0.0);
    for (int i = 0; i < n_ac; ++i) {
        double pi = 0.0;
        double qi = 0.0;
        const double vi = sol.ac_sol.V[i];
        const double ti = sol.ac_sol.theta[i];
        const size_t row = static_cast<size_t>(i) * n_ac;
        for (int j = 0; j < n_ac; ++j) {
            const double gij = G_ac[row + j];
            const double bij = B_ac[row + j];
            if (gij == 0.0 && bij == 0.0) continue;
            const double dt = ti - sol.ac_sol.theta[j];
            const double c = std::cos(dt);
            const double s = std::sin(dt);
            const double vivj = vi * sol.ac_sol.V[j];
            pi += vivj * (gij * c + bij * s);
            qi += vivj * (gij * s - bij * c);
        }
        P_calc_ac[i] = pi;
        Q_calc_ac[i] = qi;
    }

    std::vector<double> Pg_bus_mw(n_ac, 0.0), Qg_bus_mvar(n_ac, 0.0);
    const bool has_pg = (static_cast<int>(sol.ac_sol.Pg_mw.size()) == n_gen);
    const bool has_qg = (static_cast<int>(sol.ac_sol.Qg_mvar.size()) == n_gen);
    for (int g = 0; g < n_gen; ++g) {
        if (!sys.ac_grid.gens[g].in_service) continue;
        const int b = sys.ac_grid.gens[g].bus;
        if (b >= 0 && b < n_ac) {
            Pg_bus_mw[b] += has_pg ? sol.ac_sol.Pg_mw[g] : sys.ac_grid.gens[g].pg_mw;
            Qg_bus_mvar[b] += has_qg ? sol.ac_sol.Qg_mvar[g] : sys.ac_grid.gens[g].qg_mvar;
        }
    }

    std::vector<double> P_conv_ac_bus_pu(n_ac, 0.0), Q_conv_ac_bus_pu(n_ac, 0.0);
    for (int c = 0; c < n_conv; ++c) {
        if (!sys.converters[c].in_service) continue;
        P_conv_ac_bus_pu[sys.converters[c].ac_bus] += sol.P_ac_conv_pu[c];
        Q_conv_ac_bus_pu[sys.converters[c].ac_bus] += sol.Q_ac_conv_pu[c];
    }

    double max_ac_mis = 0.0;
    double sum_ac_p_pu = 0.0;
    double min_vac = std::numeric_limits<double>::infinity();
    double max_vac = 0.0;
    int vac_viols = 0;

    for (int i = 0; i < n_ac; ++i) {
        const auto& bus = sys.ac_grid.buses[i];
        sum_ac_p_pu += P_calc_ac[i];

        const double vi = sol.ac_sol.V[i];
        min_vac = std::min(min_vac, vi);
        max_vac = std::max(max_vac, vi);
        if (vi < bus.v_min - opts.v_ac_tol_pu || vi > bus.v_max + opts.v_ac_tol_pu) {
            vac_viols++;
        }

        if (bus.type == BusType::SLACK) continue;
        const double p_spec = (Pg_bus_mw[i] - bus.pd_mw) / base_mva + P_conv_ac_bus_pu[i];
        max_ac_mis = std::max(max_ac_mis, std::abs(p_spec - P_calc_ac[i]));

        if (bus.type == BusType::PQ) {
            const double q_spec = (Qg_bus_mvar[i] - bus.qd_mvar) / base_mva + Q_conv_ac_bus_pu[i];
            max_ac_mis = std::max(max_ac_mis, std::abs(q_spec - Q_calc_ac[i]));
        }
    }

    rep.max_ac_mismatch_pu = max_ac_mis;
    rep.ac_kirchhoff_ok = std::isfinite(max_ac_mis) && (max_ac_mis < opts.ac_mismatch_tol_pu);
    rep.min_v_ac_pu = min_vac;
    rep.max_v_ac_pu = max_vac;
    rep.ac_voltage_violations = vac_viols;
    rep.ac_voltage_ok = (!opts.enforce_ac_voltage_bounds) || (vac_viols == 0);
    rep.total_ac_loss_mw = sum_ac_p_pu * base_mva;

    // 2. Independently build DC conductance matrix G_dc & verify DC Kirchhoff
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
    for (int d = 0; d < n_dc; ++d) {
        P_dc_spec_pu[d] = sys.dc_buses[d].p_dc_ext_mw / base_mva;
    }
    for (int c = 0; c < n_conv; ++c) {
        if (!sys.converters[c].in_service) continue;
        P_dc_spec_pu[sys.converters[c].dc_bus] += sol.P_dc_conv_pu[c];
    }

    double max_dc_mis = 0.0;
    double sum_dc_p_pu = 0.0;
    double min_vdc = std::numeric_limits<double>::infinity();
    double max_vdc = 0.0;
    int vdc_viols = 0;
    bool dc_slack_ok = true;

    for (int d = 0; d < n_dc; ++d) {
        const auto& db = sys.dc_buses[d];
        const double vd = sol.V_dc[d];
        min_vdc = std::min(min_vdc, vd);
        max_vdc = std::max(max_vdc, vd);
        if (vd < db.v_dc_min_pu - opts.v_dc_tol_pu || vd > db.v_dc_max_pu + opts.v_dc_tol_pu) {
            vdc_viols++;
        }
        if (db.is_slack && std::abs(vd - db.v_dc_set_pu) > opts.slack_v_tol_pu) {
            dc_slack_ok = false;
        }

        double i_dc = 0.0;
        const size_t row = static_cast<size_t>(d) * n_dc;
        for (int k = 0; k < n_dc; ++k) {
            i_dc += G_dc[row + k] * sol.V_dc[k];
        }
        const double p_dc_calc = vd * i_dc;
        sum_dc_p_pu += p_dc_calc;
        max_dc_mis = std::max(max_dc_mis, std::abs(P_dc_spec_pu[d] - p_dc_calc));
    }

    rep.max_dc_mismatch_pu = max_dc_mis;
    rep.dc_kirchhoff_ok = std::isfinite(max_dc_mis) && (max_dc_mis < opts.dc_mismatch_tol_pu);
    rep.min_v_dc_pu = min_vdc;
    rep.max_v_dc_pu = max_vdc;
    rep.dc_voltage_violations = vdc_viols;
    rep.dc_voltage_ok = (vdc_viols == 0) && dc_slack_ok;
    rep.total_dc_loss_mw = sum_dc_p_pu * base_mva;

    // 3. Verify VSC converter loss model, active-power conservation & MVA rating
    double max_bal_err = 0.0;
    double max_loss_err = 0.0;
    double max_loading = 0.0;
    int mva_viols = 0;
    double sum_conv_loss_pu = 0.0;
    bool loss_nonneg_ok = true;

    for (int c = 0; c < n_conv; ++c) {
        const auto& cv = sys.converters[c];
        if (!cv.in_service) continue;

        const double pac = sol.P_ac_conv_pu[c];
        const double qac = sol.Q_ac_conv_pu[c];
        const double pdc = sol.P_dc_conv_pu[c];
        const double ploss = sol.P_loss_conv_pu[c];
        if (ploss < -1e-15) loss_nonneg_ok = false;

        const double s_pu = std::hypot(pac, qac);
        const double s_mva = s_pu * base_mva;
        const double vac = sol.ac_sol.V[cv.ac_bus];
        const double ic = s_pu / vac;
        const double ploss_model = cv.a_loss_pu + cv.b_loss_pu * ic + cv.c_loss_pu * ic * ic;

        max_loss_err = std::max(max_loss_err, std::abs(ploss - ploss_model));
        max_bal_err = std::max(max_bal_err, std::abs(pac + pdc + ploss));
        sum_conv_loss_pu += ploss;

        if (cv.s_max_mva > 0.0) {
            const double loading_pct = 100.0 * s_mva / cv.s_max_mva;
            max_loading = std::max(max_loading, loading_pct);
            if (s_mva > cv.s_max_mva + opts.s_conv_tol_mva) {
                mva_viols++;
            }
        }
    }

    rep.max_conv_balance_err_pu = max_bal_err;
    rep.max_conv_loss_model_err_pu = max_loss_err;
    rep.converter_balance_ok = loss_nonneg_ok &&
                               std::isfinite(max_bal_err) && (max_bal_err < opts.conv_loss_tol_pu) &&
                               std::isfinite(max_loss_err) && (max_loss_err < opts.conv_loss_tol_pu);
    rep.max_conv_loading_pct = max_loading;
    rep.conv_mva_violations = mva_viols;
    rep.converter_mva_ok = (mva_viols == 0);
    rep.total_conv_loss_mw = sum_conv_loss_pu * base_mva;

    rep.all_ok = rep.valid_inputs && rep.ac_kirchhoff_ok && rep.ac_voltage_ok &&
                 rep.dc_kirchhoff_ok && rep.dc_voltage_ok &&
                 rep.converter_balance_ok && rep.converter_mva_ok;
    return rep;
}

// ----------------------------------------------------------------------------
// 2. Verify Three-Phase Unbalanced Distribution Feeder & Fortescue VUF
// ----------------------------------------------------------------------------
inline ThreePhaseOracleReport verify_three_phase_feeder(
    const ThreePhaseFeeder& feeder,
    const ThreePhaseSolution& sol,
    const ThreePhaseOracleOptions& opts = ThreePhaseOracleOptions{}) {

    ThreePhaseOracleReport rep;
    const int n = static_cast<int>(feeder.nodes.size());
    if (n == 0 || feeder.base_mva_1ph <= 0.0 ||
        static_cast<int>(sol.V.size()) != n ||
        !std::isfinite(sol.reported_max_vuf_pct) ||
        !std::isfinite(sol.reported_total_loss_kw)) {
        return rep;
    }

    int slack_count = 0;
    for (int i = 0; i < n; ++i) {
        if (feeder.nodes[i].is_slack) slack_count++;
        for (int p = 0; p < 3; ++p) {
            if (!detail::is_finite_complex(sol.V[i][p]) || std::abs(sol.V[i][p]) <= 0.05) {
                return rep;
            }
            if (!detail::is_finite_complex(feeder.nodes[i].s_load_pu[p])) {
                return rep;
            }
        }
    }
    if (slack_count == 0) return rep;

    // 1. Independently invert every 3x3 mutually-coupled line impedance matrix
    //    and accumulate exact 3-phase nodal injected currents I_node = Y_bus * V
    std::vector<Vec3c> I_node(static_cast<size_t>(n));
    for (const auto& ln : feeder.lines) {
        if (!ln.in_service) continue;
        if (ln.from < 0 || ln.from >= n || ln.to < 0 || ln.to >= n || ln.from == ln.to) {
            return rep;
        }
        Mat3c Y_abc;
        if (!detail::invert_mat3c(ln.Z_abc, Y_abc)) {
            return rep;
        }
        Vec3c dV;
        for (int p = 0; p < 3; ++p) {
            dV[p] = sol.V[ln.from][p] - sol.V[ln.to][p];
        }
        const Vec3c I_ft = detail::mat3c_mul_vec3c(Y_abc, dV);
        for (int p = 0; p < 3; ++p) {
            I_node[ln.from][p] += I_ft[p];
            I_node[ln.to][p]   -= I_ft[p];
        }
    }
    rep.valid_inputs = true;

    // 2. Check slack setpoint, exact 3-phase Kirchhoff power balance,
    //    voltage bounds, total loss, and exact Fortescue IEC VUF
    const Vec3c v_slack_ref = detail::balanced_slack_voltage(feeder.v_slack_pu);
    bool slack_ok = true;
    double max_mis = 0.0;
    int worst_mis_node = -1;
    double min_v = std::numeric_limits<double>::infinity();
    double max_v = 0.0;
    int v_viols = 0;
    double max_vuf = 0.0;
    int worst_vuf_node = 0;
    double sum_p_net_pu = 0.0;
    double sum_p_load_pu = 0.0;

    for (int i = 0; i < n; ++i) {
        const auto& nd = feeder.nodes[i];
        if (nd.is_slack) {
            for (int p = 0; p < 3; ++p) {
                if (std::abs(sol.V[i][p] - v_slack_ref[p]) > opts.slack_v_tol_pu) {
                    slack_ok = false;
                }
            }
        }

        for (int p = 0; p < 3; ++p) {
            const double vmag = std::abs(sol.V[i][p]);
            min_v = std::min(min_v, vmag);
            max_v = std::max(max_v, vmag);
            if (vmag < nd.v_min_pu - opts.v_tol_pu || vmag > nd.v_max_pu + opts.v_tol_pu) {
                v_viols++;
            }

            const Complex s_calc = sol.V[i][p] * std::conj(I_node[i][p]);
            sum_p_net_pu += s_calc.real();

            if (!nd.is_slack) {
                sum_p_load_pu += nd.s_load_pu[p].real();
                const Complex s_spec = -nd.s_load_pu[p];
                const double mis = std::abs(s_calc - s_spec);
                if (mis > max_mis) {
                    max_mis = mis;
                    worst_mis_node = i;
                }
            }
        }

        const double vuf_pct = detail::compute_fortescue_vuf_pct(sol.V[i]);
        if (!std::isfinite(vuf_pct)) {
            max_vuf = std::numeric_limits<double>::infinity();
            worst_vuf_node = i;
        } else if (vuf_pct > max_vuf) {
            max_vuf = vuf_pct;
            worst_vuf_node = i;
        }
    }

    rep.slack_ok = slack_ok;
    rep.max_mismatch_pu = max_mis;
    rep.worst_mismatch_node = worst_mis_node;
    rep.kirchhoff_ok = std::isfinite(max_mis) && (max_mis < opts.mismatch_tol_pu);

    rep.min_v_pu = min_v;
    rep.max_v_pu = max_v;
    rep.voltage_violations = v_viols;
    rep.voltage_ok = (!opts.enforce_voltage_bounds) || (v_viols == 0);

    rep.max_vuf_pct_calc = max_vuf;
    rep.worst_vuf_node_calc = worst_vuf_node;
    rep.vuf_report_err_pct = std::abs(sol.reported_max_vuf_pct - max_vuf);
    rep.vuf_reported_ok = std::isfinite(max_vuf) &&
                          (rep.vuf_report_err_pct <= opts.vuf_report_tol_pct);
    rep.vuf_iec_ok = std::isfinite(max_vuf) && (max_vuf <= opts.iec_vuf_limit_pct);

    const double kw_scale = feeder.base_mva_1ph * 1000.0;
    rep.total_load_kw_calc = sum_p_load_pu * kw_scale;
    rep.total_loss_kw_calc = sum_p_net_pu * kw_scale;
    rep.loss_report_err_kw = std::abs(sol.reported_total_loss_kw - rep.total_loss_kw_calc);
    rep.loss_reported_ok = std::isfinite(rep.total_loss_kw_calc) &&
                           (rep.loss_report_err_kw <= opts.loss_report_tol_kw);

    rep.all_ok = rep.valid_inputs && rep.slack_ok && rep.kirchhoff_ok &&
                 rep.voltage_ok && rep.vuf_reported_ok && rep.loss_reported_ok &&
                 (!opts.enforce_iec_vuf_limit || rep.vuf_iec_ok);
    return rep;
}

} // namespace oracle_v6
} // namespace northstar
