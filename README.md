# NorthStar-Grid v9.0.0

**Hardware-Verified IEEE Std 519 Multi-Harmonic Power-Quality & Shunt Filter Optimizer (`v17`, IEEE-30 + 100 MW AI Data-Center 6-pulse/12-pulse rectifiers, $h \in \{5, 7, 11, 13\}$, `THD_V` `8.452% → 0.725%`, `21 → 0` violations, `||Y_h V_h - I_h||_inf = 1.55e-17`, 64-Scenario OpenMP Sweep), Cold-Load Black-Start Grid Restoration Sequencer (`v18`, IEEE-14 `6/6` steps & IEEE-30 `8/8` steps from `0 MW` blackout to `100%` critical & total load, `< 1e-13 p.u.` AC Kirchhoff residual, `[0.90, 1.10]` p.u. voltage, `<= 100%` thermal, `0` trips, 32-Scenario OpenMP Sweep), Backwards-Compatible C ABI v9 (`libnorthstar_grid.so`, 14 Symbols) + Zero-Dep Python `ctypes` SDK, AI Data-Center Microgrid & BESS (`v15`), GFM-VSM Stability (`v16`), Wide-Area Modal/PSS (`v13`), IEEE Std 738 DLR AC-OPF (`v14`), Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`), Three-Phase Unbalanced Distribution BFS & Rebalancing (`v12`), Predictor-Corrector CPF (`v9`), Two-Stage Stochastic AC-OPF (`CVaR_95`, `v10`), 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS Cyber-Defense (`v7`), OTS (`v8`), N-1-1 Cascade (`v5`), 24h AC-SCUC + BESS (`v6`), SC-AC-OPF & RK4 Transient Stability** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (`oracle/ORACLE.sha256`: `73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`, bit-exact since v1.0.0). |
| `oracle/grid_v3_oracle.hpp` | **Frozen v3 External SCUC & N-1-1 Cascade Oracle** (`oracle/ORACLE_V3.sha256`: `3b27af375e012967c20f128511b6de388bd0fafcf0bfdf2236df82b2965c2d16`). |
| `oracle/grid_v4_oracle.hpp` | **Frozen v4 External WLS State-Estimation, Cyber-Attack & OTS Oracle** (`oracle/ORACLE_V4.sha256`: `3f0736b7882790c224fbe3331e0ef530cd722902b5299fd8d2f47c64bf794240`). |
| `oracle/grid_v5_oracle.hpp` | **Frozen v5 External CPF Voltage-Stability & Stochastic AC-OPF Oracle** (`oracle/ORACLE_V5.sha256`: `17228515e9b4ceb12a1148f991733c0b854391075bff7ecbecc4eeda01677f4e`). |
| `oracle/grid_v6_oracle.hpp` | **Frozen v6 External Hybrid VSC-HVDC & 3-Phase Distribution Oracle** (`oracle/ORACLE_V6.sha256`: `def980f62a77d24c2a4d779d542db8ed2b3a30b4f69d5dfe9524b4359422ec08`). |
| `oracle/grid_v7_oracle.hpp` | **Frozen v7 External Small-Signal Modal/PSS & IEEE 738 DLR AC-OPF Oracle** (`oracle/ORACLE_V7.sha256`: `1a8fd8773a050a181470d7563d0a6fdbce17ad227ea8517039d09819a557469b`). |
| `oracle/grid_v8_oracle.hpp` | **Frozen v8 External AI-DC Microgrid+BESS & GFM-VSM Stability Oracle** (`oracle/ORACLE_V8.sha256`: `c01f68c24a5447c2440ff262b96b5d6de3269611767d49dca697072db46c9ff8`). |
| `oracle/grid_v9_oracle.hpp` | **Frozen v9 External IEEE Std 519 Multi-Harmonic & Black-Start Restoration Oracle** (`oracle/ORACLE_V9.sha256`: `d5c32df0d550fe6a87a40a553e6b592385dc8e2e529fc5597ec3fd1bf2426d5b`). Independently builds complex harmonic admittance $Y(h\omega)$ for $h \in \{5, 7, 11, 13\}$, verifies $\|Y_h V_h - I_h\|_\infty < 1e-12$, independently computes bus $\text{THD}_V$ (rejecting spoofed THD & fake voltages), verifies unfiltered violation (`> 5.0%`) vs filtered IEEE 519 compliance (`< 5.0%` at every bus), and independently verifies every black-start energization step from `0 MW` blackout for BFS graph connectivity, cranking-power budget, exact AC Kirchhoff residual `< 1e-11 p.u.`, `[0.90, 1.10]` p.u. voltage, `<= 100%` thermal loading, monotonic pickup (`0` trips), and `100%` critical & total load restoration. |
| `data/ieee_grids.hpp`, `grid_5000.hpp`, `grid_10000.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus**, **Synthetic-1000**, **Synthetic-5000**, and **Synthetic-10000** continental transmission systems + **IEEE-14-SC / IEEE-30-SC** + **100 MW AI Data-Center Microgrid**. |
| `solvers/v0..v16_*.hpp` | Dense & CSR Sparse NR, RCM Sparse LU + AVX2 (`10,000` buses), 4T N-1 Screener, SC-AC-OPF, RK4 Transient Stability, N-1-1 Cascade, 24h AC-SCUC, AC WLS Cyber-Defense (`v7`), OTS (`v8`), CPF (`v9`), Stochastic AC-OPF (`v10`), Hybrid AC/4T VSC-HVDC (`v11`), 3-Phase Distribution BFS & Rebalancing (`v12`), Modal/PSS (`v13`), IEEE 738 DLR AC-OPF (`v14`), AI-DC Microgrid+BESS (`v15`), and GFM-VSM Stability (`v16`). |
| `solvers/v17_harmonic_thd_filter.hpp` | **IEEE Std 519 Multi-Harmonic Power-Quality & Shunt Filter Optimizer**: complex FP64 harmonic nodal solver for IEEE-30 + 100 MW AI-DC 6-pulse/12-pulse rectifiers ($h \in \{5, 7, 11, 13\}$) + multi-branch Single-Tuned LC (`5th, 7th, 11th`) & C-Type Damped High-Pass (`13th`) shunt filter optimizer (`8.452% → 0.725%` THD, `-91.4%`, `1.55e-17` residual) + 4-core OpenMP 64-scenario sweep (`2.66x`, `64/64 PASS`). |
| `solvers/v18_blackstart_restoration.hpp` | **Cold-Load Black-Start Grid Restoration Sequencer**: multi-step restoration planner from `0 MW` blackout on IEEE-14 (`6` steps) & IEEE-30 (`8` steps), expanding connected cranking paths from black-start hydro/gas units to NBS generators within cranking-power budgets and picking up priority AI/hospital/substation loads with `< 1e-13 p.u.` AC Kirchhoff residual and `0` violations/trips + 4-core OpenMP 32-scenario sweep (`1.84x`, `32/32 PASS`). |
| `cabi/northstar_grid_cabi.h` & `cabi/northstar_grid_cabi.cpp` | **Unified Backwards-Compatible C99/C11 ABI v9 (`lib/libnorthstar_grid.so`)** exporting all 12 v5–v8 symbols + `ns_grid_harmonic_thd_ieee30` and `ns_grid_blackstart_restore` (`ns_grid_version() -> "9.0.0"`, `ns_grid_abi_version() -> 9`, **14 symbols**). |
| `python/northstar_grid/__init__.py`, `tests/test_cabi_v5..v9.py` | **Zero-Dependency Python `ctypes` SDK** & E2E verification tests proving 100% v5–v8 backwards compatibility and all 14 v9 C ABI symbols against the frozen oracles. |
| `tests/test_v2_physics.cpp` .. `tests/test_v9_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3, 16 v4, 16 v5, 16 v6, 16 v7, 18 v8, and **18 v9 IEEE 519 Harmonics & Black-Start tests**). |
| `scripts/bench_grid*.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json`..`results/grid_v6_results.json`, `results/grid_v7_benchmarks.json`, `results/grid_v8_benchmarks.json`, and `results/grid_v9_benchmarks.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | **14-gate CI runner** (`OMP_WAIT_POLICY=PASSIVE`): 8 Frozen Oracle SHA-256 locks → v1–v9 ASan+UBSan adversarial tests → `lib/libnorthstar_grid.so` ABI v9 + v5–v9 Python SDK E2E → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2–v9 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html`. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v9.0.0 dashboard featuring v17 IEEE 519 per-bus THD before/after chart, v18 Black-Start restoration curves, v15 AI-DC Microgrid+BESS, v16 GFM-VSM stability map, v13 Modal/PSS, v14 IEEE 738 DLR, 4T VSC-HVDC, 3-Phase Rebalancing, CPF, Stochastic OPF, 10,000-bus scaling, WLS, OTS, N-1-1, SCUC, and signed SHA-256 receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. IEEE Std 519 Multi-Harmonic Power-Quality & Shunt Filter Optimizer (`v17_harmonic_thd_filter`, Frozen v9 Oracle)

| System | Unfiltered Max `THD_V` | Filtered Max `THD_V` | Reduction | IEEE 519 Violations (`>= 5%`) | Shunt Filter Bank | Complex Residual `\|\|Y_h V_h - I_h\|\|_inf` | 64-Scenario OpenMP Sweep | Frozen v9 Oracle |
|---|---:|---:|---:|---|---:|---:|---:|---|
| **IEEE-30 + 100 MW AI-DC** | **`8.452%`** (Bus 20) | **`0.725%`** (Bus 0) | **-91.4%** | `21` → **`0`** | `76.0 MVAr` (12 LC + C-Type branches) | **`1.55e-17 p.u.`** | **2.66x** (`128.8 → 48.5 ms`, `64/64 PASS`) | **PASS** |

### 2. Cold-Load Black-Start Grid Restoration Sequencer (`v18_blackstart_restoration`, Frozen v9 Oracle)

| Grid | Restoration Steps | Blackout → Restored MW | Critical Load | Voltage Range (`[0.90, 1.10]`) | Peak Thermal (`<= 100%`) | Worst AC Kirchhoff Residual | Trips | Runtime | Frozen v9 Oracle |
|---|---:|---:|---:|---|---:|---:|---:|---:|---|
| **IEEE-14-BlackStart** | **`6 / 6 PASS`** | `0.0 → 259.0 MW` | **`100.0%`** | `[1.0022, 1.0681] p.u.` | `48.98%` | **`8.99e-15 p.u.`** | **`0`** | `0.20 ms` | **PASS** |
| **IEEE-30-BlackStart** | **`8 / 8 PASS`** | `0.0 → 243.4 MW` | **`100.0%`** | `[0.9750, 1.0819] p.u.` | `45.95%` | **`2.17e-14 p.u.`** | **`0`** | `0.70 ms` | **PASS** |

- **32-Scenario IEEE-30 Black-Start Sweep (4-Core OpenMP)**: `27.11 ms` (serial) → **`14.72 ms`** (**`1.84x`**), `32/32` oracle PASS, `max_mismatch_diff = 0.00e+00 p.u.`.

### 3. Unified Backwards-Compatible C ABI v9 (`lib/libnorthstar_grid.so`) & Python `ctypes` SDK

```python
from northstar_grid import NorthStarGrid

ng = NorthStarGrid()
print(ng.version(), ng.abi_version())          # "9.0.0", 9
harm = ng.harmonic_thd_ieee30()                # THD 8.452%->0.725% (-91.4%), viol 21->0, res=1.55e-17, Oracle v9=PASS
bs14 = ng.blackstart_restore(14)               # 6/6 steps, 0->259.0 MW (100% crit), mis=8.99e-15, trips=0, Oracle v9=PASS
bs30 = ng.blackstart_restore(30)               # 8/8 steps, 0->243.4 MW (100% crit), mis=2.17e-14, trips=0, Oracle v9=PASS
mg = ng.microgrid_bess_100mw()                 # $365245->$213936/day (-41.43%), peak 100->75 MW (-25.00%), Oracle v8=PASS
gfm = ng.gfm_vsm_stability()                   # GFL 57.23 Hz (COLLAPSE) vs GFM-VSM 59.69 Hz (RoCoF 0.726 Hz/s), Oracle v8=PASS
modal = ng.modal_pss_kundur()                  # f_ia=0.5332 Hz, zeta 0.54%->32.54%, eig_res=9.94e-14, Oracle v7=PASS
dlr = ng.dlr_opf_ieee30()                      # $6676.35->$5806.01/hr (-13.04%), Tc=49.74 C, AC_mis=1.01e-14, Oracle v7=PASS
hvdc = ng.hvdc_hybrid_ieee30()                 # 150 MW Wind -> 100 MW AI-DC, ac_mis=1.49e-14, Oracle v6=PASS
dist = ng.three_phase_rebalance_123()          # VUF 2.572%->0.029%, Loss -70.5%, mis=1.03e-13, Oracle v6=PASS
pf30 = ng.solve_ieee30()                       # mis=1.37e-14 p.u., Oracle v1=PASS
pf1000 = ng.solve_rcm_1000()                   # BW 880->26, mis=8.11e-14 p.u., Oracle v1=PASS
cpf30 = ng.cpf_margin_ieee30()                 # lambda_max=3.0136, +490.11 MW, Oracle v5=PASS
wls30 = ng.wls_cyber_check_ieee30(25.0)        # J 567.4->128.1, exact localized, Oracle v4=PASS
```

### 4. Preserved v2.0.0 – v8.0.0 Suites (100% Verified)

- **AI-DC Microgrid & BESS (`v15`)** & **GFM-VSM Stability (`v16`)**: `-41.43%` cost, `-25.00%` peak, `0.00e+00` PB/SoC err; GFL `57.23 Hz` collapse vs GFM-VSM `59.69 Hz` (`0.726 Hz/s`) (**Oracle v8: PASS**).
- **Modal Stability & PSS Optimizer (`v13`)** & **IEEE Std 738 DLR AC-OPF (`v14`)**: `Kundur` `zeta 0.54% → 32.54%`, `IEEE-30` DLR `-13.04%`, `Tc <= 75 °C` (**Oracle v7: PASS**).
- **Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`)** & **Three-Phase Unbalanced Distribution (`v12`)**: `150 MW` wind → `100 MW` AI-DC; `IEEE-123` `VUF 2.57% → 0.029%` (**Oracle v6: PASS**).
- **CPF (`v9`)**, **Stochastic AC-OPF (`v10`, `S=5`)**, **10,000-Bus Continental AC Power Flow (`v2_rcm_sparse_pf`)**, **AC WLS Cyber-Defense (`v7`)**, **OTS (`v8`)**, **N-1-1 Cascade (`v5`)**, **24h AC-SCUC + BESS (`v6`)**, **SC-AC-OPF (`v3`)**, and **RK4 Transient Stability (`v4`)**.

---

## Reproducing All 14 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all eight frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`..`ORACLE_V9.sha256`), compiles and runs v1–v9 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, builds `lib/libnorthstar_grid.so` (ABI v9) and runs `tests/test_cabi_v5.py`..`tests/test_cabi_v9.py`, runs the 4-core v2–v9 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
