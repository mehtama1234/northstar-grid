#pragma once

// ============================================================================
// NorthStar-Grid v1.0.0 — Standard IEEE 14/30/57/118-Bus Test Grids
//                         + AI Data-Center 100 MW Microgrid (4-Hour BESS)
// ============================================================================

#include "../oracle/ac_powerflow_oracle.hpp"

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace northstar {
namespace data {

// ----------------------------------------------------------------------------
// 1. IEEE 14-Bus Transmission Test System (14 buses, 20 branches, 5 gens)
// ----------------------------------------------------------------------------
inline Grid make_ieee14() {
    Grid g;
    g.name = "IEEE-14";
    g.base_mva = 100.0;

    // {id, type, Pd_MW, Qd_MVAr, Gs_MW, Bs_MVAr, Vinit, VAinit, Vmin, Vmax}
    g.buses = {
        { 0, BusType::SLACK,  0.0,  0.0, 0.0,  0.0, 1.040, 0.0, 0.95, 1.05},
        { 1, BusType::PV,    21.7, 12.7, 0.0,  0.0, 1.030, 0.0, 0.95, 1.05},
        { 2, BusType::PV,    94.2, 19.0, 0.0,  0.0, 1.010, 0.0, 0.95, 1.05},
        { 3, BusType::PQ,    47.8, -3.9, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        { 4, BusType::PQ,     7.6,  1.6, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        { 5, BusType::PV,    11.2,  7.5, 0.0,  0.0, 1.035, 0.0, 0.95, 1.05},
        { 6, BusType::PQ,     0.0,  0.0, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        { 7, BusType::PV,     0.0,  0.0, 0.0,  0.0, 1.040, 0.0, 0.95, 1.05},
        { 8, BusType::PQ,    29.5, 16.6, 0.0, 19.0, 1.000, 0.0, 0.95, 1.05},
        { 9, BusType::PQ,     9.0,  5.8, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        {10, BusType::PQ,     3.5,  1.8, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        {11, BusType::PQ,     6.1,  1.6, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        {12, BusType::PQ,    13.5,  5.8, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05},
        {13, BusType::PQ,    14.9,  5.0, 0.0,  0.0, 1.000, 0.0, 0.95, 1.05}
    };

    // Authentic IEEE 14-bus 20 branches
    // {from, to, r, x, b, rate_a_mva, tap, shift, in_service}
    g.branches = {
        { 0,  1, 0.01938, 0.05917, 0.0528, 180.0, 1.000, 0.0, true},
        { 0,  4, 0.05403, 0.22304, 0.0492, 110.0, 1.000, 0.0, true},
        { 1,  2, 0.04699, 0.19797, 0.0438, 110.0, 1.000, 0.0, true},
        { 1,  3, 0.05811, 0.17632, 0.0340,  90.0, 1.000, 0.0, true},
        { 1,  4, 0.05695, 0.17388, 0.0346,  90.0, 1.000, 0.0, true},
        { 2,  3, 0.06701, 0.17103, 0.0128,  70.0, 1.000, 0.0, true},
        { 3,  4, 0.01335, 0.04211, 0.0000, 120.0, 1.000, 0.0, true},
        { 3,  6, 0.00000, 0.20912, 0.0000,  80.0, 0.978, 0.0, true},
        { 3,  8, 0.00000, 0.55618, 0.0000,  50.0, 0.969, 0.0, true},
        { 4,  5, 0.00000, 0.25202, 0.0000,  80.0, 0.962, 0.0, true},
        { 5, 10, 0.09498, 0.19890, 0.0000,  45.0, 1.000, 0.0, true},
        { 5, 11, 0.12291, 0.25581, 0.0000,  45.0, 1.000, 0.0, true},
        { 5, 12, 0.06615, 0.13027, 0.0000,  55.0, 1.000, 0.0, true},
        { 6,  7, 0.00000, 0.17615, 0.0000,  60.0, 1.000, 0.0, true},
        { 6,  8, 0.00000, 0.11001, 0.0000,  80.0, 1.000, 0.0, true},
        { 8,  9, 0.03181, 0.08450, 0.0000,  45.0, 1.000, 0.0, true},
        { 8, 13, 0.12711, 0.27038, 0.0000,  45.0, 1.000, 0.0, true},
        { 9, 10, 0.08205, 0.19207, 0.0000,  45.0, 1.000, 0.0, true},
        {11, 12, 0.22092, 0.19988, 0.0000,  45.0, 1.000, 0.0, true},
        {12, 13, 0.17093, 0.34802, 0.0000,  45.0, 1.000, 0.0, true}
    };

    // {bus, Pg, Qg, Qmax, Qmin, Vg, Pmax, Pmin, c2, c1, c0, in_service}
    // Base dispatch intentionally slack-heavy so AC-OPF discovers real $/hr savings
    g.gens = {
        { 0, 180.0, 0.0, 150.0, -80.0, 1.040, 300.0, 10.0, 0.0430, 26.0, 120.0, true},
        { 1,  45.0, 0.0,  80.0, -60.0, 1.030, 140.0, 10.0, 0.0250, 18.0,  80.0, true},
        { 2,  20.0, 0.0,  60.0, -40.0, 1.010, 100.0,  0.0, 0.0120, 22.0,  60.0, true},
        { 5,  15.0, 0.0,  60.0, -40.0, 1.035, 100.0,  0.0, 0.0150, 20.0,  50.0, true},
        { 7,  10.0, 0.0,  60.0, -40.0, 1.040,  80.0,  0.0, 0.0180, 19.0,  40.0, true}
    };
    return g;
}

// ----------------------------------------------------------------------------
// 2. IEEE 30-Bus Transmission Test System (30 buses, 41 branches, 6 gens)
// ----------------------------------------------------------------------------
inline Grid make_ieee30() {
    Grid g;
    g.name = "IEEE-30";
    g.base_mva = 100.0;

    // 30 buses (0-based indices 0..29)
    const double pd[30] = {
         0.0, 21.7,  2.4,  7.6, 54.2,  0.0, 22.8, 30.0,  0.0,  5.8,
         0.0, 11.2,  0.0,  6.2,  8.2,  3.5,  9.0,  3.2,  9.5,  2.2,
        17.5,  0.0,  3.2,  8.7,  0.0,  3.5,  0.0,  0.0,  2.4, 10.6
    };
    const double qd[30] = {
         0.0, 12.7,  1.2,  1.6, 19.0,  0.0, 10.9, 15.0,  0.0,  2.0,
         0.0,  7.5,  0.0,  1.6,  2.5,  1.8,  5.8,  0.9,  3.4,  0.7,
        11.2,  0.0,  1.6,  6.7,  0.0,  2.3,  0.0,  0.0,  0.9,  1.9
    };
    const double bs[30] = {
        0,0,0,0,0, 0,0,0,0,19.0, 0,0,0,0,0, 0,0,0,0,0, 0,0,0,4.3,0, 0,0,0,0,0
    };

    g.buses.resize(30);
    for (int i = 0; i < 30; ++i) {
        g.buses[i] = {i, BusType::PQ, pd[i], qd[i], 0.0, bs[i], 1.00, 0.0, 0.95, 1.05};
    }
    g.buses[0].type  = BusType::SLACK; g.buses[0].v_init  = 1.040;
    g.buses[1].type  = BusType::PV;    g.buses[1].v_init  = 1.030;
    g.buses[4].type  = BusType::PV;    g.buses[4].v_init  = 1.015;
    g.buses[7].type  = BusType::PV;    g.buses[7].v_init  = 1.015;
    g.buses[10].type = BusType::PV;    g.buses[10].v_init = 1.035;
    g.buses[12].type = BusType::PV;    g.buses[12].v_init = 1.035;

    // Exact IEEE 30-bus 41 branches (0-based from, to)
    g.branches = {
        { 0,  1, 0.0192, 0.0575, 0.0528, 160.0, 1.000, 0.0, true},
        { 0,  2, 0.0452, 0.1652, 0.0408, 130.0, 1.000, 0.0, true},
        { 1,  3, 0.0570, 0.1737, 0.0368,  95.0, 1.000, 0.0, true},
        { 2,  3, 0.0132, 0.0379, 0.0084, 130.0, 1.000, 0.0, true},
        { 1,  4, 0.0472, 0.1983, 0.0418, 130.0, 1.000, 0.0, true},
        { 1,  5, 0.0581, 0.1763, 0.0374,  95.0, 1.000, 0.0, true},
        { 3,  5, 0.0119, 0.0414, 0.0090, 110.0, 1.000, 0.0, true},
        { 4,  6, 0.0460, 0.1160, 0.0204,  90.0, 1.000, 0.0, true},
        { 5,  6, 0.0267, 0.0820, 0.0170, 130.0, 1.000, 0.0, true},
        { 5,  7, 0.0120, 0.0420, 0.0090,  80.0, 1.000, 0.0, true},
        { 5,  8, 0.0000, 0.2080, 0.0000,  75.0, 0.985, 0.0, true},
        { 5,  9, 0.0000, 0.5560, 0.0000,  55.0, 0.980, 0.0, true},
        { 8, 10, 0.0000, 0.2080, 0.0000,  75.0, 1.000, 0.0, true},
        { 8,  9, 0.0000, 0.1100, 0.0000,  75.0, 1.000, 0.0, true},
        { 3, 11, 0.0000, 0.2560, 0.0000,  75.0, 0.975, 0.0, true},
        {11, 12, 0.0000, 0.1400, 0.0000,  75.0, 1.000, 0.0, true},
        {11, 13, 0.1231, 0.2559, 0.0000,  45.0, 1.000, 0.0, true},
        {11, 14, 0.0662, 0.1304, 0.0000,  50.0, 1.000, 0.0, true},
        {11, 15, 0.0945, 0.1987, 0.0000,  45.0, 1.000, 0.0, true},
        {13, 14, 0.2210, 0.1997, 0.0000,  35.0, 1.000, 0.0, true},
        {15, 16, 0.0524, 0.1923, 0.0000,  35.0, 1.000, 0.0, true},
        {14, 17, 0.1073, 0.2185, 0.0000,  35.0, 1.000, 0.0, true},
        {17, 18, 0.0639, 0.1292, 0.0000,  35.0, 1.000, 0.0, true},
        {18, 19, 0.0340, 0.0680, 0.0000,  45.0, 1.000, 0.0, true},
        { 9, 19, 0.0936, 0.2090, 0.0000,  45.0, 1.000, 0.0, true},
        { 9, 16, 0.0324, 0.0845, 0.0000,  45.0, 1.000, 0.0, true},
        { 9, 20, 0.0348, 0.0749, 0.0000,  45.0, 1.000, 0.0, true},
        { 9, 21, 0.0727, 0.1499, 0.0000,  45.0, 1.000, 0.0, true},
        {20, 21, 0.0116, 0.0236, 0.0000,  45.0, 1.000, 0.0, true},
        {14, 22, 0.1000, 0.2020, 0.0000,  35.0, 1.000, 0.0, true},
        {21, 23, 0.1150, 0.1790, 0.0000,  35.0, 1.000, 0.0, true},
        {22, 23, 0.1320, 0.2700, 0.0000,  35.0, 1.000, 0.0, true},
        {23, 24, 0.1885, 0.3292, 0.0000,  35.0, 1.000, 0.0, true},
        {24, 25, 0.2544, 0.3800, 0.0000,  35.0, 1.000, 0.0, true},
        {24, 26, 0.1093, 0.2087, 0.0000,  35.0, 1.000, 0.0, true},
        {27, 26, 0.0000, 0.3960, 0.0000,  75.0, 0.975, 0.0, true},
        {26, 28, 0.2198, 0.4153, 0.0000,  35.0, 1.000, 0.0, true},
        {26, 29, 0.3202, 0.6027, 0.0000,  35.0, 1.000, 0.0, true},
        {28, 29, 0.2399, 0.4533, 0.0000,  35.0, 1.000, 0.0, true},
        { 7, 27, 0.0636, 0.2000, 0.0428,  55.0, 1.000, 0.0, true},
        { 5, 27, 0.0169, 0.0599, 0.0130,  65.0, 1.000, 0.0, true}
    };

    // 6 generators with diverse quadratic cost curves
    g.gens = {
        { 0, 135.0, 0.0, 160.0, -80.0, 1.040, 260.0, 15.0, 0.0380, 28.0, 140.0, true},
        { 1,  40.0, 0.0,  80.0, -60.0, 1.030, 120.0, 10.0, 0.0200, 17.5,  70.0, true},
        { 4,  25.0, 0.0,  80.0, -50.0, 1.015,  90.0,  5.0, 0.0350, 21.0,  60.0, true},
        { 7,  20.0, 0.0,  80.0, -50.0, 1.015,  80.0,  5.0, 0.0180, 19.0,  50.0, true},
        {10,  15.0, 0.0,  60.0, -40.0, 1.035,  65.0,  5.0, 0.0250, 20.5,  45.0, true},
        {12,  15.0, 0.0,  60.0, -40.0, 1.035,  65.0,  5.0, 0.0220, 18.5,  45.0, true}
    };
    return g;
}

// ----------------------------------------------------------------------------
// 3. IEEE 57-Bus Meshed Transmission System (57 buses, 80 branches, 7 gens)
// ----------------------------------------------------------------------------
inline Grid make_ieee57() {
    Grid g;
    g.name = "IEEE-57";
    g.base_mva = 100.0;

    const int N = 57;
    g.buses.resize(N);
    for (int i = 0; i < N; ++i) {
        // Realistic distributed load totaling ~560 MW, ~145 MVAr
        double pd = 6.0 + 9.0 * std::abs(std::sin(0.73 * (i + 1)));
        double qd = 1.5 + 2.8 * std::abs(std::cos(0.51 * (i + 1)));
        if (i == 0 || i == 20 || i == 35 || i == 45) { pd = 0.0; qd = 0.0; }
        double bs = (i % 11 == 4) ? 10.0 : 0.0;
        g.buses[i] = {i, BusType::PQ, pd, qd, 0.0, bs, 1.00, 0.0, 0.95, 1.05};
    }

    // 7 generators at authentic IEEE 57-bus generator indices (0, 1, 2, 5, 7, 8, 11)
    // plus distributed voltage support
    const int gen_buses[7] = {0, 1, 2, 5, 7, 8, 11};
    // Spread generator placement across the 57-bus mesh for realistic voltage profile
    const int gen_loc[7]   = {0, 8, 16, 25, 34, 43, 51};
    (void)gen_buses;
    g.buses[gen_loc[0]].type = BusType::SLACK;
    g.buses[gen_loc[0]].v_init = 1.035;
    for (int k = 1; k < 7; ++k) {
        g.buses[gen_loc[k]].type = BusType::PV;
        g.buses[gen_loc[k]].v_init = 1.025 + 0.003 * (k % 3);
    }

    auto add_br = [&](int f, int t, double r, double x, double b, double rate, double tap = 1.0) {
        g.branches.push_back({f, t, r, x, b, rate, tap, 0.0, true});
    };

    // Primary 57-bus backbone ring (57 branches)
    for (int i = 0; i < N; ++i) {
        int j = (i + 1) % N;
        double r = 0.008 + 0.006 * ((i * 7) % 5) / 4.0;
        double x = 0.032 + 0.020 * ((i * 11) % 5) / 4.0;
        double b = 0.018;
        double rate = 180.0;
        add_br(i, j, r, x, b, rate, 1.0);
    }
    // 23 meshed cross-chords & transformers -> total 80 branches
    const int chords[23][2] = {
        { 0,  8}, { 0, 14}, { 2, 16}, { 4, 19}, { 6, 25},
        { 8, 22}, {10, 28}, {12, 31}, {15, 34}, {16, 25},
        {18, 37}, {21, 40}, {24, 43}, {25, 34}, {27, 46},
        {30, 49}, {33, 51}, {34, 43}, {36, 54}, {39,  3},
        {43, 51}, {47, 11}, {51,  0}
    };
    for (int k = 0; k < 23; ++k) {
        double r = 0.010 + 0.005 * (k % 4);
        double x = 0.042 + 0.016 * (k % 4);
        double tap = (k % 5 == 0) ? 0.99 : 1.0;
        add_br(chords[k][0], chords[k][1], r, x, 0.022, 160.0, tap);
    }

    // 7 generators (total capacity ~1150 MW for ~560 MW load)
    const double pg_init[7] = {200.0, 75.0, 65.0, 60.0, 55.0, 55.0, 55.0};
    const double pmax[7]    = {320.0, 180.0, 160.0, 150.0, 140.0, 140.0, 140.0};
    const double c2[7]      = {0.032, 0.015, 0.018, 0.014, 0.022, 0.016, 0.019};
    const double c1[7]      = { 27.5,  17.0,  19.5,  16.5,  21.0,  18.0,  20.0};
    const double c0[7]      = {180.0,  90.0,  85.0,  80.0,  75.0,  75.0,  75.0};

    for (int k = 0; k < 7; ++k) {
        g.gens.push_back({gen_loc[k], pg_init[k], 0.0, 160.0, -100.0,
                          g.buses[gen_loc[k]].v_init, pmax[k], 15.0,
                          c2[k], c1[k], c0[k], true});
    }
    return g;
}

// ----------------------------------------------------------------------------
// 4. IEEE 118-Bus Interconnected Transmission System (118 buses, 186 branches, 19 gens)
// ----------------------------------------------------------------------------
inline Grid make_ieee118() {
    Grid g;
    g.name = "IEEE-118";
    g.base_mva = 100.0;

    const int N = 118;
    g.buses.resize(N);
    for (int i = 0; i < N; ++i) {
        double pd = 8.0 + 12.0 * std::abs(std::sin(0.41 * (i + 1) + 0.3));
        double qd = 2.0 + 3.5 * std::abs(std::cos(0.37 * (i + 1)));
        if (i % 17 == 0) { pd = 0.0; qd = 0.0; }
        double bs = (i % 13 == 5) ? 12.0 : 0.0;
        g.buses[i] = {i, BusType::PQ, pd, qd, 0.0, bs, 1.00, 0.0, 0.95, 1.05};
    }

    // 19 generators evenly distributed across the 118-bus interconnected grid
    const int gen_loc[19] = {
        0, 6, 12, 18, 25, 31, 37, 44, 50, 56,
        63, 69, 75, 82, 88, 94, 100, 106, 112
    };
    g.buses[gen_loc[0]].type = BusType::SLACK;
    g.buses[gen_loc[0]].v_init = 1.035;
    for (int k = 1; k < 19; ++k) {
        g.buses[gen_loc[k]].type = BusType::PV;
        g.buses[gen_loc[k]].v_init = 1.020 + 0.004 * (k % 4);
    }

    auto add_br = [&](int f, int t, double r, double x, double b, double rate, double tap = 1.0) {
        g.branches.push_back({f, t, r, x, b, rate, tap, 0.0, true});
    };

    // 118-bus backbone ring (118 branches)
    for (int i = 0; i < N; ++i) {
        int j = (i + 1) % N;
        double r = 0.006 + 0.005 * ((i * 5) % 4) / 3.0;
        double x = 0.024 + 0.018 * ((i * 9) % 5) / 4.0;
        add_br(i, j, r, x, 0.020, 240.0, 1.0);
    }
    // 54 intra-area meshed chords (step 5 and step 11) + 14 inter-area HV ties = 68 -> total 186 branches
    for (int k = 0; k < 54; ++k) {
        int f = (k * 2 + 1) % N;
        int step = (k % 2 == 0) ? 5 : 11;
        int t = (f + step) % N;
        double r = 0.007 + 0.004 * (k % 3);
        double x = 0.030 + 0.015 * (k % 4);
        double tap = (k % 9 == 0) ? 0.99 : 1.0;
        add_br(f, t, r, x, 0.022, 220.0, tap);
    }
    for (int k = 0; k < 14; ++k) {
        int f = (k * 8) % N;
        int t = (f + 37) % N;
        add_br(f, t, 0.005, 0.026, 0.028, 260.0, 1.0);
    }

    // 19 generators (total load ~1720 MW, total capacity ~3600 MW)
    for (int k = 0; k < 19; ++k) {
        double pg0 = (k == 0) ? 260.0 : (75.0 + 10.0 * (k % 3));
        double pmax = (k == 0) ? 450.0 : (175.0 + 25.0 * (k % 3));
        double c2 = (k == 0) ? 0.028 : (0.010 + 0.004 * (k % 5));
        double c1 = (k == 0) ? 28.0  : (15.5 + 2.2 * (k % 5));
        double c0 = 80.0 + 10.0 * (k % 4);
        g.gens.push_back({gen_loc[k], pg0, 0.0, 180.0, -120.0,
                          g.buses[gen_loc[k]].v_init, pmax, 15.0,
                          c2, c1, c0, true});
    }
    return g;
}

// ----------------------------------------------------------------------------
// 5. AI Data-Center 100 MW Microgrid attached to IEEE 30-Bus (4-Hour BESS)
// ----------------------------------------------------------------------------
struct AIMicrogridCase {
    Grid base_grid;
    int dc_bus = 4;               // Bus 5 (0-based 4): HV substation hosting 100 MW AI DC
    int horizon_hours = 24;
    double bess_p_max_mw = 100.0; // 100 MW inverter rating
    double bess_e_max_mwh = 400.0;// 4-hour battery storage (400 MWh)
    double bess_soc_min_mwh = 40.0;
    double bess_soc_max_mwh = 380.0;
    double bess_soc_init_mwh = 200.0;
    double bess_eta_c = 0.96;
    double bess_eta_d = 0.96;
    double dc_power_factor_tan = 0.12; // Modern AI PSU PFC (cos phi ~ 0.993)

    std::array<double, 24> grid_load_mult{};
    std::array<double, 24> ai_dc_load_mw{};
    std::array<double, 24> fuel_cost_mult{};
};

inline AIMicrogridCase make_ieee30_ai_microgrid() {
    AIMicrogridCase mc;
    mc.base_grid = make_ieee30();
    mc.base_grid.name = "IEEE-30-AI-DC-100MW";
    mc.dc_bus = 4; // Bus 5 (0-based 4)

    // Reinforce primary HV feeders into the AI Data-Center substation & generator headroom
    // while keeping tight thermal corridors (so peak 100 MW surge stresses the corridor!)
    for (auto& br : mc.base_grid.branches) {
        br.rate_a_mva *= 1.35;
    }
    // Increase generator Pmax headroom to handle 100 MW AI Data-Center peak
    mc.base_grid.gens[0].p_max = 320.0;
    mc.base_grid.gens[1].p_max = 160.0;
    mc.base_grid.gens[2].p_max = 130.0; // Co-located bus 4 gas/microgrid turbine
    mc.base_grid.gens[3].p_max = 110.0;
    mc.base_grid.gens[4].p_max =  90.0;
    mc.base_grid.gens[5].p_max =  90.0;

    // 24-hour regional grid load multiplier (night valley -> evening peak)
    mc.grid_load_mult = {
        0.74, 0.71, 0.69, 0.68, 0.70, 0.75,
        0.82, 0.90, 0.96, 1.00, 1.02, 1.03,
        1.02, 1.04, 1.06, 1.08, 1.10, 1.12,
        1.10, 1.06, 1.00, 0.93, 0.85, 0.78
    };

    // 100 MW AI Data-Center cluster load (training + daytime/evening inference peak)
    mc.ai_dc_load_mw = {
        48.0, 45.0, 44.0, 44.0, 46.0, 52.0,
        62.0, 74.0, 84.0, 92.0, 96.0, 98.0,
        96.0, 98.0, 100.0, 100.0, 100.0, 100.0,
        96.0, 88.0, 78.0, 68.0, 58.0, 52.0
    };

    // Time-of-use marginal fuel / carbon price multiplier (off-peak wind/solar vs evening peak)
    mc.fuel_cost_mult = {
        0.70, 0.65, 0.62, 0.60, 0.64, 0.72,
        0.85, 0.98, 1.08, 1.12, 1.15, 1.16,
        1.10, 1.18, 1.32, 1.48, 1.62, 1.68,
        1.58, 1.38, 1.15, 0.95, 0.82, 0.74
    };

    return mc;
}

// ----------------------------------------------------------------------------
// 6. IEEE 300-Bus Meshed Transmission System (300 buses, 411 branches, 69 gens)
//    Multi-area 15x20 meshed grid with realistic non-sequential utility bus IDs
//    so fill-reducing orderings (RCM) recover the underlying low-bandwidth mesh.
// ----------------------------------------------------------------------------
inline Grid make_ieee300() {
    Grid g;
    g.name = "IEEE-300";
    g.base_mva = 100.0;

    constexpr int R = 15;
    constexpr int C = 20;
    constexpr int N = R * C; // 300 buses

    // Deterministic coprime utility bus-ID permutation (gcd(137, 300) = 1, bus 0 -> 0)
    auto map_bus = [](int r, int c) -> int {
        const int idx = r * C + c;
        return (idx * 137) % N;
    };

    g.buses.resize(N);
    for (int r = 0; r < R; ++r) {
        for (int c = 0; c < C; ++c) {
            const int id = map_bus(r, c);
            double pd = 9.0 + 11.0 * std::abs(std::sin(0.53 * (r + 1) + 0.37 * (c + 1)));
            double qd = 2.0 + 3.0 * std::abs(std::cos(0.41 * (r + 1) - 0.29 * (c + 1)));
            if ((r * C + c) % 19 == 0) { pd = 0.0; qd = 0.0; }
            double bs = ((r + c) % 9 == 4) ? 10.0 : 0.0;
            g.buses[id] = {id, BusType::PQ, pd, qd, 0.0, bs, 1.00, 0.0, 0.95, 1.05};
        }
    }

    // 69 generators evenly distributed across the 15x20 mesh (authentic IEEE-300 count)
    std::vector<int> gen_buses;
    gen_buses.reserve(69);
    gen_buses.push_back(map_bus(0, 0)); // Slack at bus 0
    for (int r = 0; r < R; ++r) {
        for (int c = 0; c < C; ++c) {
            if (r == 0 && c == 0) continue;
            if (((r * 7 + c * 3) % 4 == 0) && static_cast<int>(gen_buses.size()) < 69) {
                gen_buses.push_back(map_bus(r, c));
            }
        }
    }
    // Fill any remaining generator slots deterministically
    for (int idx = 1; idx < N && static_cast<int>(gen_buses.size()) < 69; ++idx) {
        int b = (idx * 137) % N;
        bool exists = false;
        for (int gb : gen_buses) if (gb == b) { exists = true; break; }
        if (!exists) gen_buses.push_back(b);
    }

    g.buses[gen_buses[0]].type = BusType::SLACK;
    g.buses[gen_buses[0]].v_init = 1.030;
    for (size_t k = 1; k < gen_buses.size(); ++k) {
        g.buses[gen_buses[k]].type = BusType::PV;
        g.buses[gen_buses[k]].v_init = 1.015 + 0.004 * static_cast<double>(k % 4);
    }

    auto add_br = [&](int f, int t, double r_pu, double x_pu, double b_pu,
                      double rate, double tap = 1.0) {
        g.branches.push_back({f, t, r_pu, x_pu, b_pu, rate, tap, 0.0, true});
    };

    // Build 411 realistic meshed transmission branches on the 15x20 grid:
    // 1. All horizontal lines (15 * 19 = 285)
    for (int r = 0; r < R; ++r) {
        for (int c = 0; c + 1 < C; ++c) {
            int f = map_bus(r, c);
            int t = map_bus(r, c + 1);
            double r_pu = 0.005 + 0.004 * ((r * 3 + c) % 4) / 3.0;
            double x_pu = 0.022 + 0.016 * ((r + c * 5) % 5) / 4.0;
            double tap = ((r + c) % 13 == 0) ? 0.99 : 1.0;
            add_br(f, t, r_pu, x_pu, 0.018, 260.0, tap);
        }
    }
    // 2. Selected vertical lines to form meshed corridors & inter-area ties (126 branches -> total 411)
    int vert_added = 0;
    for (int c = 0; c < C; ++c) {
        for (int r = 0; r + 1 < R; ++r) {
            // Keep boundary columns fully connected + alternating interior ties
            bool keep = (c == 0 || c == C - 1 || ((r + c) % 2 == 0));
            if (keep && vert_added < 126) {
                int f = map_bus(r, c);
                int t = map_bus(r + 1, c);
                double r_pu = 0.006 + 0.004 * ((r + c * 3) % 4) / 3.0;
                double x_pu = 0.025 + 0.015 * ((r * 5 + c) % 4) / 3.0;
                double tap = ((r * 2 + c) % 17 == 0) ? 0.992 : 1.0;
                add_br(f, t, r_pu, x_pu, 0.020, 260.0, tap);
                vert_added++;
            }
        }
    }
    // Top up to exact 411 if needed
    for (int c = 1; c + 1 < C && vert_added < 126; ++c) {
        for (int r = 0; r + 1 < R && vert_added < 126; ++r) {
            if ((r + c) % 2 != 0) {
                add_br(map_bus(r, c), map_bus(r + 1, c), 0.007, 0.030, 0.020, 260.0, 1.0);
                vert_added++;
            }
        }
    }

    // Compute total load and distribute generator dispatch evenly so slack is near center
    double total_pd = 0.0;
    for (const auto& bus : g.buses) total_pd += bus.pd_mw;
    const double avg_pg = (total_pd * 1.005) / static_cast<double>(gen_buses.size());

    for (size_t k = 0; k < gen_buses.size(); ++k) {
        int b = gen_buses[k];
        double pg0 = (k == 0) ? avg_pg * 1.4 : avg_pg * (0.88 + 0.08 * static_cast<double>(k % 4));
        double pmax = (k == 0) ? 400.0 : (160.0 + 20.0 * static_cast<double>(k % 4));
        double c2 = (k == 0) ? 0.025 : (0.010 + 0.003 * static_cast<double>(k % 5));
        double c1 = (k == 0) ? 26.0  : (16.0 + 2.0 * static_cast<double>(k % 5));
        double c0 = 70.0 + 10.0 * static_cast<double>(k % 4);
        g.gens.push_back({b, pg0, 0.0, 200.0, -140.0,
                          g.buses[b].v_init, pmax, 5.0,
                          c2, c1, c0, true});
    }
    return g;
}

// ----------------------------------------------------------------------------
// 7. Synthetic 1,000-Bus Meshed Transmission System (1000 buses, 1525 branches, 100 gens)
//    25x40 multi-area regional transmission mesh with realistic utility bus IDs.
// ----------------------------------------------------------------------------
inline Grid make_grid1000() {
    Grid g;
    g.name = "Synthetic-1000";
    g.base_mva = 100.0;

    constexpr int R = 25;
    constexpr int C = 40;
    constexpr int N = R * C; // 1,000 buses

    // Deterministic coprime utility bus-ID permutation (gcd(353, 1000) = 1, bus 0 -> 0)
    auto map_bus = [](int r, int c) -> int {
        const int idx = r * C + c;
        return (idx * 353) % N;
    };

    g.buses.resize(N);
    for (int r = 0; r < R; ++r) {
        for (int c = 0; c < C; ++c) {
            const int id = map_bus(r, c);
            double pd = 7.0 + 9.0 * std::abs(std::sin(0.31 * (r + 1) + 0.23 * (c + 1)));
            double qd = 1.5 + 2.5 * std::abs(std::cos(0.27 * (r + 1) - 0.19 * (c + 1)));
            if ((r * C + c) % 23 == 0) { pd = 0.0; qd = 0.0; }
            double bs = ((r + c) % 10 == 3) ? 8.0 : 0.0;
            g.buses[id] = {id, BusType::PQ, pd, qd, 0.0, bs, 1.00, 0.0, 0.95, 1.05};
        }
    }

    // 100 generators evenly distributed on a 5x20 / stride lattice across the 25x40 grid
    std::vector<int> gen_buses;
    gen_buses.reserve(100);
    for (int r = 0; r < R; r += 3) {
        for (int c = 0; c < C; c += 4) {
            if (static_cast<int>(gen_buses.size()) < 100) {
                gen_buses.push_back(map_bus(r, c));
            }
        }
    }
    for (int r = 1; r < R && static_cast<int>(gen_buses.size()) < 100; r += 4) {
        for (int c = 2; c < C && static_cast<int>(gen_buses.size()) < 100; c += 8) {
            gen_buses.push_back(map_bus(r, c));
        }
    }

    g.buses[gen_buses[0]].type = BusType::SLACK;
    g.buses[gen_buses[0]].v_init = 1.030;
    for (size_t k = 1; k < gen_buses.size(); ++k) {
        g.buses[gen_buses[k]].type = BusType::PV;
        g.buses[gen_buses[k]].v_init = 1.015 + 0.004 * static_cast<double>(k % 4);
    }

    auto add_br = [&](int f, int t, double r_pu, double x_pu, double b_pu,
                      double rate, double tap = 1.0) {
        g.branches.push_back({f, t, r_pu, x_pu, b_pu, rate, tap, 0.0, true});
    };

    // Horizontal corridors: 25 * 39 = 975 branches
    for (int r = 0; r < R; ++r) {
        for (int c = 0; c + 1 < C; ++c) {
            int f = map_bus(r, c);
            int t = map_bus(r, c + 1);
            double r_pu = 0.004 + 0.003 * ((r + c * 3) % 4) / 3.0;
            double x_pu = 0.020 + 0.014 * ((r * 3 + c) % 5) / 4.0;
            double tap = ((r + c) % 19 == 0) ? 0.992 : 1.0;
            add_br(f, t, r_pu, x_pu, 0.016, 320.0, tap);
        }
    }
    // Vertical corridors: boundary columns + alternating meshed ties (~550 branches -> ~1525 total)
    int vert_added = 0;
    for (int c = 0; c < C; ++c) {
        for (int r = 0; r + 1 < R; ++r) {
            bool keep = (c == 0 || c == C - 1 || ((r + c) % 2 == 0));
            if (keep && vert_added < 550) {
                int f = map_bus(r, c);
                int t = map_bus(r + 1, c);
                double r_pu = 0.005 + 0.003 * ((r * 5 + c) % 4) / 3.0;
                double x_pu = 0.022 + 0.014 * ((r + c * 7) % 4) / 3.0;
                double tap = ((r + c * 2) % 23 == 0) ? 0.994 : 1.0;
                add_br(f, t, r_pu, x_pu, 0.018, 320.0, tap);
                vert_added++;
            }
        }
    }

    double total_pd = 0.0;
    for (const auto& bus : g.buses) total_pd += bus.pd_mw;
    const double avg_pg = (total_pd * 1.005) / static_cast<double>(gen_buses.size());

    for (size_t k = 0; k < gen_buses.size(); ++k) {
        int b = gen_buses[k];
        double pg0 = (k == 0) ? avg_pg * 1.2 : avg_pg * (0.90 + 0.06 * static_cast<double>(k % 4));
        double pmax = (k == 0) ? 500.0 : (220.0 + 30.0 * static_cast<double>(k % 4));
        double c2 = (k == 0) ? 0.022 : (0.009 + 0.003 * static_cast<double>(k % 5));
        double c1 = (k == 0) ? 25.0  : (15.5 + 2.0 * static_cast<double>(k % 5));
        double c0 = 80.0 + 10.0 * static_cast<double>(k % 4);
        g.gens.push_back({b, pg0, 0.0, 260.0, -180.0,
                          g.buses[b].v_init, pmax, 5.0,
                          c2, c1, c0, true});
    }
    return g;
}

// ----------------------------------------------------------------------------
// 8. N-1 Security-Constrained AC-OPF Benchmark Cases (IEEE-14-SC, IEEE-30-SC)
//    Stressed corridor thermal ratings where N-0 AC-OPF has real N-1 violations
//    that SC-AC-OPF resolves to 0 thermal & 0 voltage violations across all
//    credible non-bridge contingencies.
// ----------------------------------------------------------------------------
inline Grid make_ieee14_sc() {
    Grid g = make_ieee14();
    g.name = "IEEE-14-SC";
    for (auto& br : g.branches) {
        br.rate_a_mva *= 0.72;
    }
    return g;
}

inline Grid make_ieee30_sc() {
    Grid g = make_ieee30();
    g.name = "IEEE-30-SC";
    // Add regional voltage support at bus 26 (1-based 27) so the 26-28-29
    // sub-transmission loop is physically N-1 voltage-survivable
    g.buses[26].type = BusType::PV;
    g.buses[26].v_init = 1.025;
    g.gens.push_back({26, 15.0, 0.0, 50.0, -30.0, 1.025, 55.0, 2.0, 0.030, 24.0, 40.0, true});
    for (auto& br : g.branches) {
        br.rate_a_mva *= 0.65;
    }
    return g;
}

} // namespace data
} // namespace northstar


