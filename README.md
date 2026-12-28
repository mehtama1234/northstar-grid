# NorthStar-Grid v2.0.0

**Hardware-Verified Large-Scale AC Power Flow (RCM Sparse LU), N-1 Security-Constrained AC-OPF, RK4 Transient Rotor-Angle Stability & AI Data-Center Microgrid Engine** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen External FP64 Physics Oracle** (SHA-256 locked, bit-exact since v1.0.0). Independently constructs dense `Y_bus`, computes exact nonlinear Kirchhoff `P_calc/Q_calc`, verifies `max(|ΔP|, |ΔQ|) < 1e-8 p.u.`, bus voltage bounds `[0.95, 1.05] p.u.`, generator `P/Q` bounds, branch thermal MVA limits `S_ij <= S_max`, and generation cost (`$/hr`). |
| `oracle/test_oracle.cpp` | Adversarial unit test suite proving the oracle accepts exact AC power flow and **rejects** voltage violations, thermal overloads, Kirchhoff mismatch `> 1e-8`, generator bound violations, and `NaN`/`Inf`. |
| `oracle/ORACLE.sha256` | Immutable SHA-256 lock (`73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`) verified on every CI run. |
| `data/ieee_grids.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus** and **Synthetic 1,000-bus** meshed transmission systems + **IEEE-14-SC / IEEE-30-SC** N-1 stressed cases + **100 MW AI Data-Center Microgrid** with a **4-hour (400 MWh / 100 MW) BESS**. |
| `solvers/v0_dense_nr.hpp` | Scalar dense Newton-Raphson AC Power Flow baseline. |
| `solvers/v1_sparse_nr.hpp` | Flat-buffer CSR `Y_bus` + Bus-Interleaved CSR Jacobian + Left-Looking Sparse Pivoted LU Newton-Raphson (`< 1e-11 p.u.`). |
| `solvers/v2_rcm_sparse_pf.hpp` | **Reverse Cuthill-McKee (RCM)** George-Liu fill-reducing ordering + Diagonal-Preferred Threshold-Pivoted Sparse LU + AVX2 norm scans (up to **48.69x** faster than dense and **12.26x** faster than natural sparse on Synthetic-1000). |
| `solvers/v2_avx2_n1_screener.hpp` | 4-Core OpenMP + AVX2/FMA parallel **N-1 Contingency Screener** with Tarjan `O(V+E)` bridge detection, warm-started nonlinear AC PF, AVX2 4-wide FP64 voltage/thermal scanners, and full oracle verification. |
| `solvers/v3_ac_opf_microgrid.hpp` | **Adjoint-Sensitivity AC-OPF** (`J^T λ = ∇L`, exact AC LMPs) + 24-hour **AI Data-Center 100 MW Microgrid & 4-Hour Battery Dispatch** co-optimizer. |
| `solvers/v3_sc_ac_opf.hpp` | Iterative **N-1 Security-Constrained AC-OPF (SC-AC-OPF)**: cutting-plane N-1 screening + coupled multi-scenario adjoint sensitivities for `Pg` and `Vg` driving post-contingency thermal & voltage violations to **0 / 0**. |
| `solvers/v4_transient_stability.hpp` | **4th-Order Runge-Kutta (RK4)** classical multi-machine swing equation simulator with exact Kron-reduced `Y_red` (pre-fault, 3-phase fault, post-fault), `< 1e-12` pre-fault equilibrium, and exact Critical Clearing Time (CCT) bisection. |
| `tests/test_v2_physics.cpp` | Adversarial v2.0.0 physics unit test suite verifying RK4 `O(dt^4)` convergence (`p = 3.94`), pre-fault equilibrium & CCT separatrix, RCM sparse equivalence across 14–1000 buses, and independent frozen-oracle SC-AC-OPF N-1 audits. |
| `scripts/bench_grid.cpp` | 4-core v2.0.0 benchmark & oracle verification suite emitting `results/grid_v2_results.json` and `results/leaderboard_grid_4t.json`. |
| `scripts/run_all_gates.sh` | 6-gate CI runner: Oracle SHA-256 lock → Oracle ASan+UBSan tests → v2 Physics ASan+UBSan tests → Zero-warning `-Werror` AVX2 build → 4T benchmark & oracle verification → SHA-256 signed `results/grid_receipt.json`. |
| `site/index.html` | Self-contained **Zero-CDN** interactive dashboard populated directly from `results/grid_v2_results.json`. |

---

## Verified 4-Core Hardware Results (Intel Xeon x86_64 AVX2+FMA, `OMP_NUM_THREADS=4`)

### 1. Large-Scale AC Power Flow Scaling (`v0_dense` vs `v1_sparse` vs `v2_rcm_sparse`)

| Grid | Buses / Branches / Gens | RCM Bandwidth (Nat → RCM) | `v0_dense` (µs) | `v1_sparse` (µs) | `v2_rcm` (µs) | `v2` vs `v0` | `v2` vs `v1` | Max Mismatch (p.u.) | Frozen Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **IEEE-14** | 14 / 20 / 5 | 7 → **5** | 25.39 | 45.84 | 36.60 | 0.69x | 1.25x | `3.89e-15` | PASS |
| **IEEE-30** | 30 / 41 / 6 | 22 → **9** | 115.41 | 158.24 | 106.33 | 1.09x | 1.49x | `1.37e-14` | PASS |
| **IEEE-57** | 57 / 80 / 7 | 56 → **13** | 586.55 | 369.84 | 378.94 | 1.55x | 0.98x | `2.57e-14` | PASS |
| **IEEE-118** | 118 / 186 / 19 | 117 → **30** | 3,106.47 | 1,171.45 | 2,114.88 | 1.47x | 0.55x | `4.40e-14` | PASS |
| **IEEE-300** | 300 / 411 / 69 | 260 → **14** (18.6x) | 22,236.00 | 6,678.26 | **2,740.16** | **8.11x** | **2.44x** | `1.48e-13` | PASS |
| **Synthetic-1000** | 1,000 / 1,479 / 100 | 880 → **26** (33.8x) | 2,149,991.96 | 541,445.62 | **44,159.24** | **48.69x** | **12.26x** | `8.11e-14` | PASS |

### 2. N-1 Security-Constrained AC-OPF (`v3_sc_ac_opf`)

| Case | N-1 Screened | Base N-0 AC-OPF ($/hr) | N-1 SC-AC-OPF ($/hr) | Security Cost Delta | Critical N-1 (Before → After) | Worst Post-Cont. Loading | Post-Cont. Thermal / Voltage Viol | Runtime (ms) | Frozen Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **IEEE-14-SC** | 19 | \$5,860.20 | \$5,889.76 | +\$29.55/hr (+0.50%) | 3 → **0** | 100.40% → **77.02%** | **0 / 0** | 163.78 | PASS (19/19) |
| **IEEE-30-SC** | 38 | \$5,637.72 | \$5,628.81 | -\$8.91/hr (-0.16%) | 1 → **0** | 79.75% → **78.74%** | **0 / 0** | 308.04 | PASS (38/38) |

### 3. Transient Rotor-Angle Stability (`v4_transient_stability` RK4)

- **RK4 Convergence Order (`tests/test_v2_physics.cpp`)**: `dt = 0.005 → 0.0025 → 0.00125 s`, Richardson ratio `15.335`, measured order **`p = 3.9388`** (`O(dt^4)` verified).

| Grid | Machines | 3-Phase Fault Event | Pre-Fault Eq. Mismatch | Critical Clearing Time (CCT) | Stable Spread (`< CCT`) | Unstable Spread (`> CCT`) | Separatrix (`< 180°`) |
|---|---:|---|---:|---:|---:|---:|---|
| **IEEE-14** | 5 | Bus 0 bolted 3-ph (trip Br 0) | `1.75e-15 p.u.` | **0.1656 s** | 122.46° | 4,559.42° | VERIFIED |
| **IEEE-30** | 6 | Bus 0 bolted 3-ph (trip Br 0) | `6.44e-15 p.u.` | **0.2254 s** | 134.36° | 3,283.36° | VERIFIED |

### 4. 24-Hour AI Data-Center 100 MW Microgrid + 4-Hour (400 MWh) BESS Co-OPF (IEEE-30)

| Metric | No Battery | With 4-Hour BESS | Delta |
|---|---:|---:|---:|
| Daily Generation Cost | \$180,989.46 | \$177,220.63 | **-\$3,768.83/day (-2.08%)** |
| Peak AI DC Net Load | 100.00 MW | 96.00 MW | **-4.00 MW shaved** |
| Max Feeder Line Loading | 66.21% | 60.77% | **-5.44% relieved** |
| BESS Energy Discharged / Final SoC | 0.00 MWh / — | 208.80 MWh / 206.16 MWh | Cyclic SoC ≥ 200 MWh |
| 4T Runtime / Oracle Verification | — | 3,330.22 ms | **24/24 hours PASS** (`worst mis = 3.35e-14 p.u.`) |

---

## Reproducing All 6 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Runs the frozen oracle SHA-256 check, ASan+UBSan adversarial unit tests (`oracle/test_oracle.cpp` and `tests/test_v2_physics.cpp`), zero-warning `-Werror` AVX2+FMA+OpenMP release build, full 4T benchmark suite (`results/grid_v2_results.json`), and SHA-256 receipt signing (`results/grid_receipt.json`). Open `site/index.html` directly in any browser for the Zero-CDN interactive dashboard.
