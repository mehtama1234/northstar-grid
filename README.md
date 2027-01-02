# NorthStar-Grid v11.0.0

**Hardware-Verified Predictor-Corrector Continuation Power Flow (CPF) & Optimal Shunt VAR Voltage-Collapse Margin Uplift Engine (`v21`, IEEE-14 `+21.01%` & IEEE-30 `+20.69%` collapse margin uplift, exact AC Kirchhoff `< 4e-14 p.u.`, Jacobian $\sigma_{\min}$ ratio `0.007–0.018`, 64-Scenario OpenMP Sweep `3.14x`), Multi-Area Interconnected Tie-Line AGC + Governor Frequency Restoration Solver (`v22`, 2-Area & 3-Area 100 MW AI-Campus load step, NERC BAL-001 nadir `59.76–59.79 Hz > 59.5 Hz`, steady-state `|f - 60| < 1e-8 Hz` & `|ACE| < 1e-8`, independent RK4 error `< 2e-11`, 64-Disturbance OpenMP Sweep), Backwards-Compatible C ABI v11 (`libnorthstar_grid.so`, 18 Symbols) + Zero-Dep Python `ctypes` SDK, Exact AC-OPF LMP (`v19`), IEC 60909 3-Phase Short-Circuit (`v20`), IEEE Std 519 Harmonics (`v17`), Cold-Load Black-Start (`v18`), AI-DC Microgrid+BESS (`v15`), GFM-VSM Stability (`v16`), Wide-Area Modal/PSS (`v13`), IEEE Std 738 DLR AC-OPF (`v14`), Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`), Three-Phase Unbalanced Distribution BFS & Rebalancing (`v12`), CPF (`v9`), Two-Stage Stochastic AC-OPF (`v10`), 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS Cyber-Defense (`v7`), OTS (`v8`), N-1-1 Cascade (`v5`), 24h AC-SCUC + BESS (`v6`), SC-AC-OPF & RK4 Transient Stability** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (`oracle/ORACLE.sha256`: `73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`, bit-exact since v1.0.0). |
| `oracle/grid_v3_oracle.hpp` .. `oracle/grid_v10_oracle.hpp` | **Frozen v3–v10 External FP64 Physics Oracles** (`ORACLE_V3.sha256`..`ORACLE_V10.sha256`): SCUC & N-1-1, WLS Cyber-Defense & OTS, CPF & Stochastic AC-OPF, VSC-HVDC & 3-Phase Distribution, Modal/PSS & IEEE 738 DLR, AI-DC Microgrid+BESS & GFM-VSM, IEEE 519 Harmonics & Black-Start, and AC-OPF LMP & IEC 60909 Short-Circuit. |
| `oracle/grid_v11_oracle.hpp` | **Frozen v11 External CPF+VAR & Multi-Area Tie-Line AGC Oracle** (`oracle/ORACLE_V11.sha256`: `397689a140811ad92be159ec17faf34aa39004556efed067e7b3c25bb466a4b8`). Independently verifies exact AC Kirchhoff mismatch (`< 1e-11 p.u.`) at every traced loading point $\lambda_k$, strict monotonicity up to saddle-node bifurcation $\lambda_{\max}$, near-singular Jacobian $\sigma_{\min}$ & $|\det(J)|$ drop, beyond-collapse non-convergence, PQ-only VAR budget & overvoltage guard, and `>= 15%` margin uplift; independently re-integrates multi-area coupled swing + governor + turbine + tie-line + integral AGC ODEs via fine-step RK4 (`max_traj_err < 1e-9`), verifying steady-state `|f - 60.0| < 1e-3 Hz`, `|ACE| < 1e-3`, tie-line conservation, and NERC BAL-001 nadir `> 59.5 Hz`. |
| `data/ieee_grids.hpp`, `grid_5000.hpp`, `grid_10000.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus**, **Synthetic-1000**, **Synthetic-5000**, and **Synthetic-10000** continental transmission systems + **IEEE-14-SC / IEEE-30-SC** + **100 MW AI Data-Center Microgrid**. |
| `solvers/v0..v20_*.hpp` | Dense & CSR Sparse NR, RCM Sparse LU + AVX2 (`10,000` buses), 4T N-1 Screener, SC-AC-OPF, RK4 Transient Stability, N-1-1 Cascade, 24h AC-SCUC, AC WLS Cyber-Defense (`v7`), OTS (`v8`), CPF (`v9`), Stochastic AC-OPF (`v10`), Hybrid AC/4T VSC-HVDC (`v11`), 3-Phase Distribution (`v12`), Modal/PSS (`v13`), IEEE 738 DLR AC-OPF (`v14`), AI-DC Microgrid+BESS (`v15`), GFM-VSM (`v16`), IEEE 519 Harmonics (`v17`), Cold-Load Black-Start (`v18`), AC-OPF LMP (`v19`), and IEC 60909 Short-Circuit (`v20`). |
| `solvers/v21_voltage_collapse_cpf.hpp` | **Predictor-Corrector CPF & Optimal Shunt VAR Voltage-Collapse Margin Optimizer**: traces full $P\text{–}V$ nose curves on IEEE-14 & IEEE-30 (`AC_mis <= 3.97e-14 p.u.`), computes $\lambda_{\max}$, weakest bus, Jacobian $\sigma_{\min}$ & $|\det(J)|$ drop, optimizes PQ-bus shunt VAR for `+20.69%..+21.01%` margin uplift + 4-core OpenMP 64-scenario loading/contingency sweep (`64/64 PASS`, `diff = 0.00e+00`). |
| `solvers/v22_multiarea_agc.hpp` | **Multi-Area Interconnected Tie-Line AGC + Governor Frequency Restoration Solver**: solves 2-area & 3-area coupled swing/governor/tie-line/AGC dynamics under a `100 MW` AI-campus load step comparing uncontrolled droop vs coordinated tie-line bias AGC (`ss|df| < 1e-8 Hz`, `ss|ACE| < 1e-8`, BAL-001 nadir `59.76–59.79 Hz`, `rk4_err <= 1.74e-11`) + 4-core OpenMP 64-disturbance sweep (`64/64 PASS`, `diff = 0.00e+00 Hz`). |
| `cabi/northstar_grid_cabi.h` & `cabi/northstar_grid_cabi.cpp` | **Unified Backwards-Compatible C99/C11 ABI v11 (`lib/libnorthstar_grid.so`)** exporting all 16 v5–v10 symbols + `ns_grid_voltage_collapse_cpf_ieee30` and `ns_grid_multiarea_agc_bench` (`ns_grid_version() -> "11.0.0"`, `ns_grid_abi_version() -> 11`, **18 symbols**). |
| `python/northstar_grid/__init__.py`, `tests/test_cabi_v5..v11.py` | **Zero-Dependency Python `ctypes` SDK** & E2E verification tests proving 100% v5–v10 backwards compatibility and all 18 v11 C ABI symbols against the frozen oracles. |
| `tests/test_v2_physics.cpp` .. `tests/test_v11_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3, 16 v4, 16 v5, 16 v6, 16 v7, 18 v8, 18 v9, 20 v10, and **20 v11 CPF+VAR & Multi-Area AGC tests**). |
| `scripts/bench_grid*.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json`..`results/grid_v6_results.json` and `results/grid_v7_benchmarks.json`..`results/grid_v11_benchmarks.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | **16-gate CI runner** (`OMP_WAIT_POLICY=PASSIVE`): 10 Frozen Oracle SHA-256 locks → v1–v11 ASan+UBSan adversarial tests → `lib/libnorthstar_grid.so` ABI v11 + v5–v11 Python SDK E2E → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2–v11 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html`. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v11.0.0 dashboard featuring v21 IEEE-30 CPF+VAR $P\text{–}V$ nose curves, v22 3-Area Tie-Line AGC frequency restoration trajectories, v19 AC-OPF LMP, v20 IEC 60909 Short-Circuit, v17 Harmonics, v18 Black-Start, v15 Microgrid+BESS, v16 GFM-VSM, v13 Modal/PSS, v14 DLR, HVDC, 3-Phase Rebalancing, CPF, Stochastic OPF, 10,000-bus scaling, WLS, OTS, N-1-1, SCUC, and signed SHA-256 receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. Continuation Power Flow & Optimal Shunt VAR Margin Uplift (`v21_voltage_collapse_cpf`, Frozen v11 Oracle)

| Grid | $\lambda_{\max}$ (Base → VAR) | Collapse Margin (Base → VAR) | Margin Uplift | Shunt VAR | Weakest Bus (Base Nose $V$) | Jacobian $\sigma_{\min}$ Ratio | $|\det(J)|$ Ratio | AC Kirchhoff Residual | Frozen v11 Oracle |
|---|---:|---:|---:|---:|---|---:|---:|---:|---|
| **IEEE-14-CPF-VAR** | `2.2387 → 2.4990` | `320.83 → 388.23 MW` | **`+21.01%`** | `135.0 MVAr` | Bus 13 (`0.4524 p.u.`) | **`0.018`** | `2.04e-06` | **`3.97e-14 p.u.`** | **PASS** |
| **IEEE-30-CPF-VAR** | `2.1233 → 2.3557` | `273.40 → 329.97 MW` | **`+20.69%`** | `60.0 MVAr` | Bus 29 (`0.4675 p.u.`) | **`0.007`** | `7.48e-11` | **`3.54e-14 p.u.`** | **PASS** |

- **64-Scenario IEEE-30 CPF Loading/Contingency Sweep (4-Core OpenMP)**: `654.27 ms` (serial) → **`208.42 ms`** (**`3.14x`**), `64/64` oracle PASS, `max_lambda_diff = 0.00e+00`.

### 2. Multi-Area Interconnected Tie-Line AGC + Governor Frequency Restoration (`v22_multiarea_agc`, Frozen v11 Oracle)

| System (100 MW AI-Campus Step) | Droop Nadir | Droop Steady-State $\|\Delta f\|$ | Droop Steady-State $\|P_{\text{tie}}\|$ | AGC Nadir (NERC BAL-001) | AGC Steady-State $\|f - 60\|$ | AGC Steady-State $\|\text{ACE}\|$ | Independent RK4 Error | Frozen v11 Oracle |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| **2-Area-100MW-AI-Campus** | `59.7583 Hz` | `0.1422 Hz` | `50.24 MW` | **`59.7618 Hz`** (`> 59.5`) | **`8.21e-09 Hz`** | **`6.92e-09 p.u.`** | **`9.68e-12`** | **PASS** |
| **3-Area-100MW-AI-Campus** | `59.7874 Hz` | `0.0952 Hz` | `66.67 MW` | **`59.7893 Hz`** (`> 59.5`) | **`6.20e-09 Hz`** | **`7.37e-09 p.u.`** | **`1.74e-11`** | **PASS** |

- **64-Disturbance 3-Area AGC Sweep (4-Core OpenMP)**: `64/64` oracle PASS, `max_nadir_diff = 0.00e+00 Hz`, `min_nadir = 59.6738 Hz > 59.5 Hz`, `max_ss_df = 1.00e-08 Hz`.

### 3. Unified Backwards-Compatible C ABI v11 (`lib/libnorthstar_grid.so`) & Python `ctypes` SDK

```python
from northstar_grid import NorthStarGrid

ng = NorthStarGrid()
print(ng.version(), ng.abi_version())          # "11.0.0", 11
vc = ng.voltage_collapse_cpf_ieee30()          # lam 2.1233->2.3557, +20.69% (60 MVAr), AC=3.54e-14, Oracle v11=PASS
agc = ng.multiarea_agc_bench()                 # 3-Area 100 MW, nadir=59.7893 Hz, ss|df|=6.20e-9, RK4=1.74e-11, Oracle v11=PASS
lmp = ng.lmp_opf_ieee30()                      # Cost=$5428.21/hr, LMP=$20.44..$22.77/MWh, FTR=$109.76/hr, Oracle v10=PASS
sc = ng.short_circuit_ieee30()                 # 120/120 faults, Max I''k=8.80 kA (Bus 1 3PH), Duty=32.76%, Oracle v10=PASS
harm = ng.harmonic_thd_ieee30()                # THD 8.452%->0.725% (-91.4%), viol 21->0, Oracle v9=PASS
bs30 = ng.blackstart_restore(30)               # 8/8 steps, 0->243.4 MW (100% crit), trips=0, Oracle v9=PASS
```

### 4. Preserved v2.0.0 – v10.0.0 Suites (100% Verified)

- **AC-OPF LMP (`v19`)** & **IEC 60909 Short-Circuit (`v20`)**: IEEE-14 & IEEE-30 congested LMP (`KKT <= 1.78e-13`, positive FTR surplus); `56/56` & `120/120` faults (`||Y*Z - I||_inf <= 4.00e-15`) (**Oracle v10: PASS**).
- **IEEE 519 Harmonics (`v17`)** & **Cold-Load Black-Start (`v18`)**: `THD 8.452% → 0.725%` (`21 → 0` violations); IEEE-14 `6/6` & IEEE-30 `8/8` restoration (**Oracle v9: PASS**).
- **AI-DC Microgrid & BESS (`v15`)** & **GFM-VSM Stability (`v16`)**: `-41.43%` cost, `-25.00%` peak; GFL `57.23 Hz` collapse vs GFM-VSM `59.69 Hz` (**Oracle v8: PASS**).
- **Modal Stability & PSS (`v13`)** & **IEEE Std 738 DLR AC-OPF (`v14`)**: `Kundur` `zeta 0.54% → 32.54%`; `IEEE-30` DLR `-13.04%` (**Oracle v7: PASS**).
- **Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`)** & **Three-Phase Distribution (`v12`)**: `150 MW` wind → `100 MW` AI-DC; `IEEE-123` `VUF 2.57% → 0.029%` (**Oracle v6: PASS**).
- **CPF (`v9`)**, **Stochastic AC-OPF (`v10`, `S=5`)**, **10,000-Bus Continental AC Power Flow (`v2_rcm_sparse_pf`)**, **AC WLS Cyber-Defense (`v7`)**, **OTS (`v8`)**, **N-1-1 Cascade (`v5`)**, **24h AC-SCUC + BESS (`v6`)**, **SC-AC-OPF (`v3`)**, and **RK4 Transient Stability (`v4`)**.

---

## Reproducing All 16 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all ten frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`..`ORACLE_V11.sha256`), compiles and runs v1–v11 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, builds `lib/libnorthstar_grid.so` (ABI v11) and runs `tests/test_cabi_v5.py`..`tests/test_cabi_v11.py`, runs the 4-core v2–v11 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
