# NorthStar-Grid v5.0.0

**Hardware-Verified Predictor-Corrector Continuation Power Flow (CPF) P-V Nose Curve & Voltage Collapse Margin, Two-Stage Stochastic Multi-Scenario AC-OPF (`CVaR_95`), Unified C ABI (`libnorthstar_grid.so`) + Zero-Dep Python `ctypes` SDK, 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS State Estimation & +25-Sigma Cyber-Attack Defense (Chi-Square + `r_N`), Optimal Transmission Switching (OTS) Braess-Paradox Relief, 4-Core OpenMP N-1-1 Cascading Blackout Resilience, 24-Hour AC-SCUC with Wind/Solar & 100 MW AI Data-Center BESS Co-Optimization, N-1 SC-AC-OPF & RK4 Transient Stability Engine** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (SHA-256 locked, bit-exact since v1.0.0). Independently constructs dense `Y_bus`, computes exact nonlinear Kirchhoff `P_calc/Q_calc`, verifies `max(|ΔP|, |ΔQ|) < 1e-8 p.u.`, bus voltage bounds `[0.95, 1.05] p.u.`, generator `P/Q` bounds, branch thermal MVA limits `S_ij <= S_max`, and generation cost (`$/hr`). |
| `oracle/ORACLE.sha256` | Immutable v1 oracle SHA-256 lock (`73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`), verified bit-exact on every CI run. |
| `oracle/grid_v3_oracle.hpp` | **Frozen v3 External SCUC & N-1-1 Cascade Oracle** (SHA-256 locked in `oracle/ORACLE_V3.sha256`). Verifies 24-hour SCUC min up/down-times, ramp limits, `P_min*u <= P <= P_max*u`, spinning reserve margin, BESS SoC bounds & round-trip conservation, hourly AC-PF via frozen v1 `oracle::verify`, and N-1-1 post-cascade Kirchhoff + thermal + load-shed accounting. |
| `oracle/ORACLE_V3.sha256` | Immutable v3 oracle SHA-256 lock (`3b27af375e012967c20f128511b6de388bd0fafcf0bfdf2236df82b2965c2d16`), verified bit-exact on every CI run. |
| `oracle/grid_v4_oracle.hpp` | **Frozen v4 External WLS State-Estimation, Cyber-Attack & OTS Oracle** (SHA-256 locked in `oracle/ORACLE_V4.sha256`). Independently evaluates exact nonlinear `h(x)`, `r = z - h(x)`, `J(x)`, stationarity `||H^T R^-1 r||_inf < 1e-6`, Chi-Square attack detection & exact spoofed meter localization; also verifies OTS graph connectivity, frozen v1 physics, and strictly lower generation cost. |
| `oracle/ORACLE_V4.sha256` | Immutable v4 oracle SHA-256 lock (`3f0736b7882790c224fbe3331e0ef530cd722902b5299fd8d2f47c64bf794240`), verified bit-exact on every CI run. |
| `oracle/grid_v5_oracle.hpp` | **Frozen v5 External CPF Voltage-Stability & Stochastic AC-OPF Oracle** (SHA-256 locked in `oracle/ORACLE_V5.sha256`). Independently verifies every traced `(lambda_k, V_k, theta_k)` along the `P-V` nose curve satisfies exact scaled Kirchhoff (`< 1e-10 p.u.`), strictly monotonic loading up to `lambda_max > 1.0`, non-convergence/singularity at `lambda_max + delta`, and exact MW margin & weakest bus voltage; also independently verifies base + ALL `S` stochastic recourse scenarios via frozen v1 `oracle::verify`, recourse ramp bounds `|P_g^(s) - P_g^(0)| <= R_max`, and exact `E[Cost]` & `CVaR_95` (`< 1e-6`). |
| `oracle/ORACLE_V5.sha256` | Immutable v5 oracle SHA-256 lock (`17228515e9b4ceb12a1148f991733c0b854391075bff7ecbecc4eeda01677f4e`), verified on every CI run. |
| `data/ieee_grids.hpp`, `grid_5000.hpp`, `grid_10000.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus**, **Synthetic-1000**, **Synthetic-5000**, and **Synthetic-10000** continental transmission systems + **IEEE-14-SC / IEEE-30-SC** + **100 MW AI Data-Center Microgrid** with **4-hour (400 MWh) BESS**. |
| `solvers/v0..v8_*.hpp` | Dense & CSR Sparse NR, RCM Sparse LU + AVX2 (`10,000` buses in `1.84 s`), 4T N-1 Screener, SC-AC-OPF, RK4 Transient Stability, N-1-1 Cascade, 24h AC-SCUC, AC WLS Cyber-Defense (`v7`), and OTS Braess-Relief (`v8`). |
| `solvers/v9_continuation_pf.hpp` | **Predictor-Corrector Continuation Power Flow (CPF)** on `IEEE-14`, `IEEE-30`, and `IEEE-57` with augmented Jacobian `[J_x, dF/dlambda; e_k^T]`, local parameterization, adaptive nose refinement, and `< 1e-12 p.u.` fixed-lambda polish (100% verified by frozen v5 oracle). |
| `solvers/v10_stochastic_ac_opf.hpp` | **Two-Stage Stochastic Multi-Scenario AC-OPF (`S = 5` scenarios: Base Forecast, Wind Drop, Cloud Transient, AI-DC Spike, Compound Peak)** on `IEEE-30` with generator recourse ramp limits `|P_g^(s) - P_g^(0)| <= R_max`, proving `0` violations (`6/6` base+scenarios PASS frozen v1+v5 oracles) and strictly lower `E[Cost]` & `CVaR_95` vs deterministic dispatch. |
| `cabi/northstar_grid_cabi.h` & `cabi/northstar_grid_cabi.cpp` | **Unified C99/C11 ABI (`lib/libnorthstar_grid.so`)** exporting `ns_grid_version`, `ns_grid_abi_version`, `ns_grid_solve_ieee30`, `ns_grid_solve_rcm_1000`, `ns_grid_cpf_margin_ieee30`, and `ns_grid_wls_cyber_check_ieee30` (built with `-O3 -march=native -fopenmp -fPIC -shared -Wall -Wextra -Werror`). |
| `python/northstar_grid/__init__.py` & `tests/test_cabi_v5.py` | **Zero-Dependency Python `ctypes` SDK** & E2E verification test exercising all 6 exported C ABI symbols against the frozen oracles. |
| `tests/test_v2_physics.cpp`, `test_v3_oracle.cpp`, `test_v4_oracle.cpp`, `test_v5_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3 tests, 16 v4 tests, and **16 v5 CPF + Stochastic AC-OPF tests**). |
| `scripts/bench_grid*.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json` through `results/grid_v5_results.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | **10-gate CI runner**: Frozen v1+v3+v4+v5 Oracle SHA-256 locks → v1–v5 ASan+UBSan adversarial tests → `lib/libnorthstar_grid.so` build + Python SDK E2E test → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2–v5 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html` rebuild. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v5.0.0 dashboard with interactive `P-V` nose curve SVG, Stochastic AC-OPF `CVaR_95` matrix, 10,000-bus scaling, WLS cyber-defense, OTS, N-1-1, SCUC, and signed SHA-256 receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. Continuation Power Flow (CPF) Voltage Collapse Margin (`v9_continuation_pf`, Frozen v5 Oracle `< 1e-10 p.u.`)

| Grid | Buses / Branches | Traced Pts | `lambda_max` | Base Load | Max Load | MW Margin | Weakest Bus (`V_min`) | Worst Mis (p.u.) | Beyond-Nose | Runtime | Frozen v5 Oracle |
|---|---:|---:|---:|---:|---:|---:|---|---:|---|---:|---|
| **IEEE-14** | 14 / 20 | 20 | **4.5442** | 259.00 MW | 1,176.94 MW | **+917.94 MW** | Bus 13 (`0.5417 p.u.`) | `2.57e-13` | SINGULAR | **2.11 ms** | **PASS** |
| **IEEE-30** | 30 / 41 | 13 | **3.0136** | 243.40 MW | 733.51 MW | **+490.11 MW** | Bus 29 (`0.5176 p.u.`) | `3.78e-13` | SINGULAR | **13.69 ms** | **PASS** |
| **IEEE-57** | 57 / 80 | 39 | **10.7380** | 620.13 MW | 6,658.93 MW | **+6,038.80 MW** | Bus 29 (`0.5242 p.u.`) | `6.44e-13` | SINGULAR | **56.48 ms** | **PASS** |

### 2. Two-Stage Stochastic Multi-Scenario AC-OPF (`v10_stochastic_ac_opf`, `S = 5` on IEEE-30)

| Metric / Scenario | Prob | Deterministic Base-Only | Stochastic Two-Stage AC-OPF | Savings / Verdict | Frozen v1+v5 Oracle |
|---|---:|---:|---:|---|---|
| **Expected Cost `E[Cost]`** | 100% | \$5,973.15/hr | **\$5,924.47/hr** | **-\$48.68/hr (-0.82%)** | **6/6 PASS (`1.72e-14`)** |
| **Tail Risk `CVaR_95`** | 5% tail | \$7,247.25/hr | **\$6,815.25/hr** | **-\$432.00/hr (-5.96%)** | **0/0/0 Ramp/Therm/Volt Viols** |
| **Runtime & Max Ramp Used** | — | — | `150.81 ms` | `Max Ramp = 14.62 MW <= R_max` | **PASS** |

### 3. Unified C ABI (`lib/libnorthstar_grid.so`) & Python `ctypes` SDK

```python
from northstar_grid import NorthStarGrid

ng = NorthStarGrid()
print(ng.version(), ng.abi_version())          # "5.0.0", 5
pf30 = ng.solve_ieee30()                       # mis=1.37e-14 p.u., Oracle v1=PASS
pf1000 = ng.solve_rcm_1000()                   # BW 880->26, mis=8.11e-14 p.u., Oracle v1=PASS
cpf30 = ng.cpf_margin_ieee30()                 # lambda_max=3.0136, +490.11 MW, Oracle v5=PASS
wls30 = ng.wls_cyber_check_ieee30(25.0)        # J 567.4->128.1, exact localized, Oracle v4=PASS
```

### 4. Preserved v2.0.0, v3.0.0 & v4.0.0 Suites (100% Verified)

- **10,000-Bus Continental AC Power Flow (`v2_rcm_sparse_pf`)**: `Synthetic-10000` (10,000B/14,799E/500G), BW `1,989 -> 26` (**76.5x**), **1.84 s**, `mis = 9.22e-14 p.u.`, **Oracle v1: PASS**.
- **5,000-Bus Continental AC Power Flow**: `Synthetic-5000`, BW `1,233 -> 26` (**47.4x**), **667.9 ms** (**6.40x vs v1**), `mis = 6.89e-14 p.u.`, **Oracle v1: PASS**.
- **AC WLS State Estimation & +25-Sigma Cyber-Defense (`v7`)**: `IEEE-30` (`J: 567.4 -> 128.1`, `max|dV| = 2.71e-3`, `2.63 ms`) & `IEEE-118` (`J: 1083.6 -> 555.1`, `max|dV| = 8.93e-4`, `154.4 ms`), **100% exact meter localization (Oracle v4: PASS)**.
- **Optimal Transmission Switching (`v8`)**: `IEEE-14-OTS` (**-34.32%**) & `IEEE-30-OTS` (**-37.28%**), connected & **Oracle v1+v4: PASS**.
- **N-1-1 Cascading Blackout (`v5`)**: `IEEE-30` (`117/117`) & `IEEE-57` (`117/117`) surviving pairs verified (**Oracle v1+v3: PASS**).
- **24-Hour AC-SCUC + Wind/Solar + BESS (`v6`)**: \$190,983.33 → **\$166,577.03** (**-12.78%**), **24/24 hours PASS**.
- **N-1 SC-AC-OPF (`v3`)**, **RK4 Transient Stability (`v4`, CCT 0.1656 s / 0.2254 s)** & **24h AI DC Microgrid (`-2.08%`, 24/24 PASS)**.

---

## Reproducing All 10 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all four frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`, `ORACLE_V4.sha256`, `ORACLE_V5.sha256`), compiles and runs v1–v5 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, builds `lib/libnorthstar_grid.so` and runs `tests/test_cabi_v5.py`, runs the 4-core v2–v5 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
