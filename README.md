# NorthStar-Grid v3.0.0

**Hardware-Verified Continental 5,000-Bus AC Power Flow (RCM Sparse LU), 4-Core OpenMP N-1-1 Cascading Blackout Resilience, 24-Hour Security-Constrained Unit Commitment (SCUC) with Wind/Solar & 100 MW AI Data-Center BESS Co-Optimization, N-1 SC-AC-OPF & RK4 Transient Stability Engine** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (SHA-256 locked, bit-exact since v1.0.0). Independently constructs dense `Y_bus`, computes exact nonlinear Kirchhoff `P_calc/Q_calc`, verifies `max(|ΔP|, |ΔQ|) < 1e-8 p.u.`, bus voltage bounds `[0.95, 1.05] p.u.`, generator `P/Q` bounds, branch thermal MVA limits `S_ij <= S_max`, and generation cost (`$/hr`). |
| `oracle/ORACLE.sha256` | Immutable v1 oracle SHA-256 lock (`73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`), verified bit-exact on every CI run. |
| `oracle/grid_v3_oracle.hpp` | **Frozen v3 External SCUC & N-1-1 Cascade Oracle** (SHA-256 locked in `oracle/ORACLE_V3.sha256`). Verifies 24-hour SCUC min up/down-times, ramp-up/down limits, `P_min*u <= P <= P_max*u`, spinning reserve margin (`sum(u*P_max - P) + BESS_reserve >= max_online + 10% renewable`), BESS SoC bounds & round-trip energy conservation, and exact hourly AC-PF via frozen v1 `oracle::verify`; also verifies N-1-1 post-cascade Kirchhoff `< 1e-8 p.u.`, `S_ij <= S_max`, and exact tripped-line/load-shed accounting. |
| `oracle/ORACLE_V3.sha256` | Immutable v3 oracle SHA-256 lock (`3b27af375e012967c20f128511b6de388bd0fafcf0bfdf2236df82b2965c2d16`), verified on every CI run. |
| `data/ieee_grids.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus** and **Synthetic-1000** meshed transmission systems + **IEEE-14-SC / IEEE-30-SC** N-1 stressed cases + **100 MW AI Data-Center Microgrid** with a **4-hour (400 MWh / 100 MW) BESS**. |
| `data/grid_5000.hpp` | **5,000-Bus Synthetic Continental Transmission Grid** (`make_synthetic_5000()`: 5,000 buses, 7,399 branches, 250 generators across a 25×200 East-West multi-area mesh), Kirchhoff-feasible and verified to `< 1e-11 p.u.` by frozen v1 oracle. |
| `solvers/v0_dense_nr.hpp` | Scalar dense Newton-Raphson AC Power Flow baseline. |
| `solvers/v1_sparse_nr.hpp` | Flat-buffer CSR `Y_bus` + Bus-Interleaved CSR Jacobian + Left-Looking Sparse Pivoted LU Newton-Raphson (`< 1e-11 p.u.`). |
| `solvers/v2_rcm_sparse_pf.hpp` | **Reverse Cuthill-McKee (RCM)** George-Liu fill-reducing ordering + Diagonal-Preferred Threshold-Pivoted Sparse LU + AVX2 norm scans (up to **43.1x** faster than dense on 1,000 buses and **6.4–8.5x** faster than natural sparse with **47.4x** bandwidth reduction on 5,000 buses). |
| `solvers/v2_avx2_n1_screener.hpp` | 4-Core OpenMP + AVX2/FMA parallel **N-1 Contingency Screener** with Tarjan `O(V+E)` bridge detection and full oracle verification. |
| `solvers/v3_ac_opf_microgrid.hpp` | **Adjoint-Sensitivity AC-OPF** (`J^T λ = ∇L`, exact AC LMPs) + 24-hour **AI Data-Center 100 MW Microgrid & 4-Hour BESS** co-optimizer. |
| `solvers/v3_sc_ac_opf.hpp` | Iterative **N-1 Security-Constrained AC-OPF (SC-AC-OPF)**: cutting-plane N-1 screening + coupled multi-scenario adjoint sensitivities driving post-contingency thermal & voltage violations to **0 / 0**. |
| `solvers/v4_transient_stability.hpp` | **4th-Order Runge-Kutta (RK4)** classical multi-machine swing equation simulator (`O(dt^4)` verified, `p = 3.94`) with exact Kron-reduced `Y_red` and Critical Clearing Time (CCT) bisection. |
| `solvers/v5_n11_cascade.hpp` | **4-Core OpenMP N-1-1 Double-Contingency Cascading Blackout Simulator**: screens critical `(line_i, line_j)` double outages on IEEE-30 & IEEE-57, simulates progressive thermal overload tripping (`S_ij > 1.15 * S_max`) + emergency corrective redispatch/load-shedding, and verifies **100%** of surviving states against frozen v1 + v3 oracles. |
| `solvers/v6_scuc_renewables.hpp` | **24-Hour AC Security-Constrained Unit Commitment (AC-SCUC)** with Wind/Solar (10% reserve) + 100 MW AI Data Center + 4-Hour BESS arbitrage & spinning reserve co-optimization: exact state-space Dynamic Programming with AC-PF voltage/thermal screening + ramp-constrained Adjoint AC-OPF achieving **-12.78%** verified daily cost reduction (`24/24` hours PASS on v1 + v3 oracles). |
| `tests/test_v2_physics.cpp` & `tests/test_v3_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, and 16 adversarial v3 SCUC/N-1-1 tests in `test_v3_oracle.cpp`). |
| `scripts/bench_grid.cpp` & `scripts/bench_grid_v3.cpp` | 4-core v2 & v3 hardware benchmark suites emitting `results/grid_v2_results.json`, `results/grid_v3_results.json` (`measured_on_silicon: true`, `gpu_measured: false`), and `results/leaderboard_grid_4t.json`. |
| `scripts/run_all_gates.sh` | 7-gate CI runner: Frozen v1+v3 Oracle SHA-256 locks → v1/v2/v3 ASan+UBSan adversarial tests → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2+v3 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html` rebuild. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v3.0.0 dashboard populated directly from verified v2 + v3 silicon results and signed receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. Continental AC Power Flow Scaling (14 to 5,000 Buses — Frozen v1 Oracle `< 1e-11 p.u.`)

| Grid | Buses / Branches / Gens | RCM Bandwidth (Nat → RCM) | `v0_dense` | `v1_sparse` | `v2_rcm` | `v2` vs `v1` | Max Mismatch (p.u.) | Frozen v1 Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| **IEEE-14** | 14 / 20 / 5 | 7 → **5** | 21.19 µs | 46.95 µs | 36.37 µs | 1.29x | `3.89e-15` | PASS |
| **IEEE-30** | 30 / 41 / 6 | 22 → **9** | 183.87 µs | 144.61 µs | 104.42 µs | 1.38x | `1.37e-14` | PASS |
| **IEEE-57** | 57 / 80 / 7 | 56 → **13** | 671.35 µs | 517.37 µs | 465.85 µs | 1.11x | `2.57e-14` | PASS |
| **IEEE-118** | 118 / 186 / 19 | 117 → **30** | 3.38 ms | 1.66 ms | 2.63 ms | 0.63x | `4.40e-14` | PASS |
| **IEEE-300** | 300 / 411 / 69 | 260 → **14** (18.6x) | 24.96 ms | 7.94 ms | **3.28 ms** | **2.42x** | `1.48e-13` | PASS |
| **Synthetic-1000** | 1,000 / 1,479 / 100 | 880 → **26** (33.8x) | 1,900.91 ms | 439.26 ms | **44.06 ms** | **9.97x** | `8.11e-14` | PASS |
| **Synthetic-5000** | 5,000 / 7,399 / 250 | 1,233 → **26** (**47.4x**) | — | 3,992.57 ms | **625.21 ms** | **6.39x** | `6.89e-14` | **PASS** |

### 2. 4-Core OpenMP N-1-1 Double-Contingency Cascading Blackout Simulator (`v5_n11_cascade`)

| Grid | Double-Outage Pairs | Survived | Cascades Triggered (`> 1.15 S_max`) | Lines Tripped | Max Cascade Depth | Avg / Worst Load Shed | Worst Mismatch (p.u.) | 4T Runtime | Frozen v1+v3 Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **IEEE-30** | 117 | **117 / 117** | 19 | 47 | 4 stages | 17.15% / 82.51% | `6.01e-12` | **48.39 ms** | **PASS (117/117)** |
| **IEEE-57** | 117 | **117 / 117** | 26 | 227 | 8 stages | 19.13% / 80.51% | `9.37e-12` | **140.25 ms** | **PASS (117/117)** |

### 3. 24-Hour AC-SCUC + Wind/Solar + 100 MW AI Data Center + 4-Hour BESS (`v6_scuc_renewables`, IEEE-30)

| Metric | Naive All-On Baseline | Optimized AC-SCUC + BESS | Delta / Verdict |
|---|---:|---:|---|
| 24-Hour Total Cost (Fuel + Startup/Shutdown) | \$190,983.33 | **\$166,577.03** | **-\$24,406.30/day (-12.78%)** |
| Committed Generator Unit-Hours | 144 / 144 | **86 / 144** | **-58 unit-hours de-committed** |
| BESS Energy Discharged / Final SoC | 0.00 MWh / 200.00 MWh | 185.29 MWh / **201.00 MWh** | Cyclic SoC ≥ 200 MWh PASS |
| Frozen v1 + v3 Oracle Verification | 24/24 PASS | **24/24 PASS** (`1,063.6 ms`) | Worst mismatch `7.09e-12 p.u.` |

### 4. N-1 SC-AC-OPF, RK4 Transient Stability & 24h AI Microgrid (v2.0.0 Preserved)

- **SC-AC-OPF (`v3_sc_ac_opf`)**: `IEEE-14-SC` (19/19 N-1 secure, 3 → **0** critical, 0/0 thermal/voltage violations, +\$29.55/hr); `IEEE-30-SC` (38/38 N-1 secure, 1 → **0** critical, 0/0 violations, -\$8.91/hr).
- **RK4 Transient Stability (`v4_transient_stability`)**: Verified `O(dt^4)` order `p = 3.9388`; `IEEE-14` CCT = **0.1656 s** (`1.75e-15` pre-fault eq); `IEEE-30` CCT = **0.2254 s** (`6.44e-15` pre-fault eq).
- **24h AI Data-Center Microgrid (`v3_ac_opf_microgrid`)**: Daily cost \$180,989.46 → \$177,220.63 (**-\$3,768.83/day, -2.08%**), 4.00 MW peak shaved, **24/24 hours PASS**.

---

## Reproducing All 7 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies both frozen oracle SHA-256 locks (`ORACLE.sha256` & `ORACLE_V3.sha256`), compiles and runs v1 + v2 + v3 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, runs the 4-core v2 + v3 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
