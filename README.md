# NorthStar-Grid v4.0.0

**Hardware-Verified 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS State Estimation & +25-Sigma Cyber-Attack Defense (Chi-Square + `r_N`), Optimal Transmission Switching (OTS) Braess-Paradox Relief, 4-Core OpenMP N-1-1 Cascading Blackout Resilience, 24-Hour AC-SCUC with Wind/Solar & 100 MW AI Data-Center BESS Co-Optimization, N-1 SC-AC-OPF & RK4 Transient Stability Engine** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (SHA-256 locked, bit-exact since v1.0.0). Independently constructs dense `Y_bus`, computes exact nonlinear Kirchhoff `P_calc/Q_calc`, verifies `max(|ΔP|, |ΔQ|) < 1e-8 p.u.`, bus voltage bounds `[0.95, 1.05] p.u.`, generator `P/Q` bounds, branch thermal MVA limits `S_ij <= S_max`, and generation cost (`$/hr`). |
| `oracle/ORACLE.sha256` | Immutable v1 oracle SHA-256 lock (`73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`), verified bit-exact on every CI run. |
| `oracle/grid_v3_oracle.hpp` | **Frozen v3 External SCUC & N-1-1 Cascade Oracle** (SHA-256 locked in `oracle/ORACLE_V3.sha256`). Verifies 24-hour SCUC min up/down-times, ramp-up/down limits, `P_min*u <= P <= P_max*u`, spinning reserve margin, BESS SoC bounds & round-trip conservation, and hourly AC-PF via frozen v1 `oracle::verify`; also verifies N-1-1 post-cascade Kirchhoff `< 1e-8 p.u.`, `S_ij <= S_max`, and tripped-line/load-shed accounting. |
| `oracle/ORACLE_V3.sha256` | Immutable v3 oracle SHA-256 lock (`3b27af375e012967c20f128511b6de388bd0fafcf0bfdf2236df82b2965c2d16`), verified bit-exact on every CI run. |
| `oracle/grid_v4_oracle.hpp` | **Frozen v4 External WLS State-Estimation, Cyber-Attack & OTS Oracle** (SHA-256 locked in `oracle/ORACLE_V4.sha256`). Independently evaluates exact nonlinear `h(x)`, `r = z - h(x)`, `J(x) = sum((r_i/sigma_i)^2)`, normal-equation stationarity `||H^T R^-1 r||_inf < 1e-6`, Chi-Square attack detection & exact spoofed meter localization; also independently verifies OTS graph connectivity (0 isolated buses/loads), frozen v1 Kirchhoff + thermal + voltage bounds, and strictly lower generation cost vs all-lines-closed baseline. |
| `oracle/ORACLE_V4.sha256` | Immutable v4 oracle SHA-256 lock (`3f0736b7882790c224fbe3331e0ef530cd722902b5299fd8d2f47c64bf794240`), verified on every CI run. |
| `data/ieee_grids.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus** and **Synthetic-1000** meshed transmission systems + **IEEE-14-SC / IEEE-30-SC** N-1 stressed cases + **100 MW AI Data-Center Microgrid** with a **4-hour (400 MWh / 100 MW) BESS**. |
| `data/grid_5000.hpp` | **5,000-Bus Synthetic Continental Transmission Grid** (`make_synthetic_5000()`: 5,000 buses, 7,399 branches, 250 generators across a 25×200 East-West mesh). |
| `data/grid_10000.hpp` | **10,000-Bus Synthetic Continental Transmission Grid** (`make_synthetic_10000()`: 10,000 buses, 14,799 branches, 500 generators across a 25×400 5-zone East-West continental mesh), solved by `v2_rcm_sparse_pf` in **1.86 s** to `9.22e-14 p.u.` mismatch and verified by frozen v1 oracle. |
| `solvers/v0_dense_nr.hpp` & `solvers/v1_sparse_nr.hpp` | Dense & Natural-Order CSR Sparse Left-Looking LU Newton-Raphson AC Power Flow baselines. |
| `solvers/v2_rcm_sparse_pf.hpp` | **Reverse Cuthill-McKee (RCM)** George-Liu fill-reducing ordering + Diagonal-Preferred Threshold-Pivoted Sparse LU + AVX2 norm scans (**76.5x** bandwidth reduction on 10,000 buses: `1,989 -> 26`). |
| `solvers/v2_avx2_n1_screener.hpp` | 4-Core OpenMP + AVX2/FMA parallel **N-1 Contingency Screener** with Tarjan `O(V+E)` bridge detection. |
| `solvers/v3_ac_opf_microgrid.hpp` & `solvers/v3_sc_ac_opf.hpp` | **Adjoint-Sensitivity AC-OPF**, **24-Hour AI Data-Center Microgrid & BESS**, and iterative cutting-plane **N-1 SC-AC-OPF** (`0/0` post-contingency violations). |
| `solvers/v4_transient_stability.hpp` | **RK4** classical multi-machine swing equation simulator (`O(dt^4)` verified, `p = 3.94`) with Kron-reduced `Y_red` and CCT bisection. |
| `solvers/v5_n11_cascade.hpp` | **4-Core OpenMP N-1-1 Double-Contingency Cascading Blackout Simulator** on IEEE-30 & IEEE-57 (`100%` surviving states verified on v1 + v3 oracles). |
| `solvers/v6_scuc_renewables.hpp` | **24-Hour AC-SCUC** with Wind/Solar (10% reserve) + 100 MW AI Data Center + 4-Hour BESS (**-12.78%** daily cost savings, `24/24` hours PASS on v1 + v3 oracles). |
| `solvers/v7_wls_state_estimation.hpp` | **AC WLS State Estimator + Chi-Square & Exact Largest Normalized Residual (`r_N`) Cyber-Attack Detector** on `IEEE-30` & `IEEE-118`: recovers `(V, theta)` to `< 3e-3 p.u.`, detects `+25 sigma` meter spoofing, localizes the exact corrupted meter (`100%` precision/recall), quarantines it, and re-estimates cleanly (`||H^T R^-1 r||_inf < 1e-9`, verified by frozen v4 oracle). |
| `solvers/v8_ots_switching.hpp` | **Optimal Transmission Switching (OTS) Co-Optimizer** on Braess-paradox congested `IEEE-14-OTS` & `IEEE-30-OTS` networks: 4-core OpenMP non-bridge `k=1,2` switching + AC-OPF relieving thermal bottlenecks and cutting generation cost by **-34.32%** / **-37.28%** (100% verified by frozen v1 + v4 oracles). |
| `tests/test_v2_physics.cpp`, `tests/test_v3_oracle.cpp`, `tests/test_v4_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3 SCUC/N-1-1 tests, and 16 v4 WLS/Cyber-Attack/OTS tests). |
| `scripts/bench_grid.cpp`, `bench_grid_v3.cpp`, `bench_grid_v4.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json`, `results/grid_v3_results.json`, and `results/grid_v4_results.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | 8-gate CI runner: Frozen v1+v3+v4 Oracle SHA-256 locks → v1/v2/v3/v4 ASan+UBSan adversarial tests → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2+v3+v4 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html` rebuild. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v4.0.0 dashboard populated directly from verified v2 + v3 + v4 silicon results and signed receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. Continental AC Power Flow Scaling (14 to 10,000 Buses — Frozen v1 Oracle `< 1e-11 p.u.`)

| Grid | Buses / Branches / Gens | RCM Bandwidth (Nat → RCM) | `v0_dense` | `v1_sparse` | `v2_rcm` | Speedup / Reduction | Max Mismatch (p.u.) | Frozen v1 Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| **IEEE-14** | 14 / 20 / 5 | 7 → **5** | 30.52 µs | 61.86 µs | 36.14 µs | 1.71x vs v1 | `3.89e-15` | PASS |
| **IEEE-30** | 30 / 41 / 6 | 22 → **9** | 121.83 µs | 148.69 µs | 106.55 µs | 1.40x vs v1 | `1.37e-14` | PASS |
| **IEEE-57** | 57 / 80 / 7 | 56 → **13** | 581.38 µs | 382.05 µs | 437.79 µs | 0.87x vs v1 | `2.57e-14` | PASS |
| **IEEE-118** | 118 / 186 / 19 | 117 → **30** | 4.06 ms | 1.43 ms | 2.23 ms | 0.64x vs v1 | `4.40e-14` | PASS |
| **IEEE-300** | 300 / 411 / 69 | 260 → **14** (18.6x) | 22.39 ms | 7.34 ms | **3.11 ms** | **2.36x vs v1** | `1.48e-13` | PASS |
| **Synthetic-1000** | 1,000 / 1,479 / 100 | 880 → **26** (33.8x) | 2,086.65 ms | 461.83 ms | **48.02 ms** | **9.62x vs v1** | `8.11e-14` | PASS |
| **Synthetic-5000** | 5,000 / 7,399 / 250 | 1,233 → **26** (47.4x) | — | 4,130.50 ms | **723.54 ms** | **5.71x vs v1** | `6.89e-14` | **PASS** |
| **Synthetic-10000** | 10,000 / 14,799 / 500 | 1,989 → **26** (**76.5x**) | — | — | **1,861.70 ms** | **76.5x BW** | `9.22e-14` | **PASS** |

### 2. AC WLS State Estimation & +25-Sigma Cyber-Attack Defense (`v7_wls_state_estimation`)

| Grid | States / Meas (PMUs) | Spoofed Meter (+25σ) | `J(x)` Pre → Post (vs χ²₀.₉₉) | Max `r_N` Pre → Post | Max `|ΔV|` (p.u.) | Runtime | Frozen v4 Oracle |
|---|---:|---|---:|---:|---:|---:|---|
| **IEEE-30** | 59 / 203 (10 PMUs) | `P_flow(bus 0->1)` | `567.39` (`>186.4`) → **`128.14`** (`<=185.3`) | `20.96` → **`2.77`** | **`2.71e-3`** | **3.23 ms** | **PASS (100% Exact)** |
| **IEEE-118** | 235 / 860 (41 PMUs) | `P_flow(bus 117->0)` | `1083.59` (`>710.2`) → **`555.05`** (`<=709.1`) | `22.99` → **`2.89`** | **`8.93e-4`** | **161.15 ms** | **PASS (100% Exact)** |

### 3. Optimal Transmission Switching (OTS) Braess-Paradox Relief (`v8_ots_switching`)

| Grid | Opened Lines | All-Closed AC-OPF | OTS Switched AC-OPF | Verified Savings | Max Line Loading | Connected (0 Iso) | Frozen v1+v4 Oracle |
|---|---|---:|---:|---:|---:|---|---|
| **IEEE-14-OTS** | `L3(1-3), L5(2-3)` | \$7,141.99/hr | **\$4,690.73/hr** | **-\$2,451.26/hr (-34.32%)** | `99.42%` → **`54.82%`** | **YES** | **PASS (`242.2 ms`)** |
| **IEEE-30-OTS** | `L5(1-5)` | \$7,251.39/hr | **\$4,547.89/hr** | **-\$2,703.50/hr (-37.28%)** | `99.48%` → **`50.80%`** | **YES** | **PASS (`1,064.8 ms`)** |

### 4. Preserved v2.0.0 & v3.0.0 Suites (100% Verified)

- **N-1-1 Cascading Blackout (`v5_n11_cascade`)**: `IEEE-30` (117/117 survived & verified, 19 cascades, 47 trips, `63.6 ms`); `IEEE-57` (117/117 survived & verified, 26 cascades, 227 trips, `138.4 ms`).
- **24-Hour AC-SCUC + Wind/Solar + BESS (`v6_scuc_renewables`, IEEE-30)**: \$190,983.33 → **\$166,577.03** (**-\$24,406.30/day, -12.78%**), 86/144 unit-hrs, **24/24 hours PASS** (`v1 + v3` oracles).
- **N-1 SC-AC-OPF (`v3_sc_ac_opf`)**: `IEEE-14-SC` (19/19 N-1 secure, `0/0` thermal/voltage violations); `IEEE-30-SC` (38/38 N-1 secure, `0/0` violations).
- **RK4 Transient Stability (`v4_transient_stability`)**: Verified `O(dt^4)` order `p = 3.9388`; `IEEE-14` CCT = **0.1656 s**, `IEEE-30` CCT = **0.2254 s**.
- **24h AI Data-Center Microgrid (`v3_ac_opf_microgrid`)**: Daily cost \$180,989.46 → \$177,220.63 (**-2.08%**), **24/24 hours PASS**.

---

## Reproducing All 8 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all three frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`, `ORACLE_V4.sha256`), compiles and runs v1 + v2 + v3 + v4 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, runs the 4-core v2 + v3 + v4 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
