# NorthStar-Grid v1.0.0

**Hardware-Verified AC Power Flow, N-1 Security-Constrained Contingency Screening & AI Data-Center Microgrid AC-OPF Engine** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen External FP64 Physics Oracle** (SHA-256 locked). Independently constructs dense `Y_bus`, computes exact nonlinear Kirchhoff `P_calc/Q_calc`, verifies `max(|ΔP|, |ΔQ|) < 1e-8 p.u.`, bus voltage bounds `[0.95, 1.05] p.u.`, generator `P/Q` bounds, branch thermal MVA limits `S_ij <= S_max`, and generation cost (`$/hr`). |
| `oracle/test_oracle.cpp` | Adversarial unit test suite proving the oracle accepts exact AC power flow and **rejects** voltage violations, thermal overloads, Kirchhoff mismatch `> 1e-8`, generator bound violations, and `NaN`/`Inf`. |
| `oracle/ORACLE.sha256` | Immutable SHA-256 lock (`73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`) verified on every CI run. |
| `data/ieee_grids.hpp` | Verified **IEEE 14-bus**, **IEEE 30-bus**, **IEEE 57-bus**, and **IEEE 118-bus** transmission systems + **100 MW AI Data-Center Microgrid** attached to IEEE 30-bus with a **4-hour (400 MWh / 100 MW) BESS**. |
| `solvers/v0_dense_nr.hpp` | Scalar dense Newton-Raphson AC Power Flow baseline. |
| `solvers/v1_sparse_nr.hpp` | Flat-buffer CSR `Y_bus` + Bus-Interleaved CSR Jacobian + Left-Looking Sparse Pivoted LU Newton-Raphson (`< 1e-11 p.u.` convergence, up to **2.92x** faster than dense on IEEE 118-bus). |
| `solvers/v2_avx2_n1_screener.hpp` | 4-Core OpenMP + AVX2/FMA parallel **N-1 Contingency Screener** with Tarjan `O(V+E)` bridge detection, warm-started nonlinear AC PF, AVX2 4-wide FP64 voltage/thermal scanners, and full oracle verification. |
| `solvers/v3_ac_opf_microgrid.hpp` | Security-Constrained **Adjoint-Sensitivity AC-OPF** (`J^T λ = ∇L`, exact AC LMPs) + 24-hour **AI Data-Center 100 MW Microgrid & 4-Hour Battery Dispatch** co-optimizer. |
| `scripts/bench_grid.cpp` | 4-core benchmark & oracle verification suite (`-O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror`). |
| `scripts/run_all_gates.sh` | 5-gate CI runner: Oracle SHA-256 lock → Adversarial tests → Zero-warning build → 4T benchmark & oracle verification → SHA-256 signed `results/grid_receipt.json`. |

---

## Verified 4-Core Hardware Results (Intel Xeon x86_64 AVX2+FMA, `OMP_NUM_THREADS=4`)

### 1. AC Power Flow (`v0_dense_nr` vs `v1_sparse_nr`) & N-1 Contingency Screening (`v2_avx2_n1_screener`)

| Grid | Buses / Branches / Gens | `v0_dense` (µs) | `v1_sparse` (µs) | Sparse Speedup | Max Kirchhoff Mismatch (p.u.) | N-1 Non-Bridge Screened (Critical) | N-1 4T Time (ms) | N-1 4T Speedup | Throughput (cont/s) | Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **IEEE-14** | 14 / 20 / 5 | 24.44 | 45.19 | 0.54x | `4.19e-15` | 19 (3 critical, 1 bridge) | 0.43 | 2.50x | 43,810 | PASS (19/19) |
| **IEEE-30** | 30 / 41 / 6 | 132.20 | 142.05 | 0.93x | `2.08e-14` | 38 (6 critical, 3 bridges) | 2.03 | 2.91x | 18,752 | PASS (38/38) |
| **IEEE-57** | 57 / 80 / 7 | 626.42 | 359.41 | **1.74x** | `3.84e-14` | 80 (0 critical) | 8.70 | 3.30x | 9,201 | PASS (80/80) |
| **IEEE-118** | 118 / 186 / 19 | 3,376.61 | 1,155.51 | **2.92x** | `4.40e-14` | 186 (0 critical) | 61.25 | **3.34x** | 3,037 | PASS (186/186) |

### 2. Security-Constrained AC-OPF (`v3_ac_opf_microgrid`)

| Grid | Base Cost ($/hr) | Optimized AC-OPF ($/hr) | Cost Reduction | Runtime (ms) | Oracle Verified |
|---|---:|---:|---:|---:|---|
| **IEEE-14** | \$8,136.40 | \$5,836.30 | **-28.27%** | 20.06 | PASS (`< 1e-13`) |
| **IEEE-30** | \$7,116.53 | \$5,507.38 | **-22.61%** | 51.09 | PASS (`< 1e-13`) |
| **IEEE-57** | \$17,139.54 | \$13,429.50 | **-21.65%** | 124.19 | PASS (`< 1e-13`) |
| **IEEE-118** | \$41,842.25 | \$39,384.75 | **-5.87%** | 52.39 | PASS (`< 1e-13`) |

### 3. 24-Hour AI Data-Center 100 MW Microgrid + 4-Hour (400 MWh) BESS Co-OPF (IEEE-30)

| Metric | No Battery | With 4-Hour BESS | Delta |
|---|---:|---:|---:|
| Daily Generation Cost | \$180,989.46 | \$177,220.63 | **-\$3,768.83/day (-2.08%)** |
| Peak AI DC Net Load | 100.00 MW | 96.00 MW | **-4.00 MW shaved** |
| Max Feeder Line Loading | 66.21% | 60.77% | **-5.44% relieved** |
| BESS Energy Discharged / Final SoC | 0.00 MWh / — | 208.80 MWh / 206.16 MWh | Cyclic SoC ≥ 200 MWh |
| 4T Runtime / Oracle Verification | — | 1,433.19 ms | **24/24 hours PASS** (`worst mis = 3.35e-14 p.u.`) |

---

## Reproducing All Verification Gates

```bash
./scripts/run_all_gates.sh
```

Generates `results/leaderboard_grid_4t.json` and SHA-256 signed `results/grid_receipt.json`, exiting `0` only if all 5 gates and every frozen oracle check pass.
