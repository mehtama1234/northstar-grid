# NorthStar-Grid v8.0.0

**Hardware-Verified AI Data-Center Behind-the-Meter Microgrid & BESS Peak-Shaving Co-Optimizer (`v15`, 100 MW AI DC + 60 MW Solar + 40 MW Firm Gas + 200 MWh/50 MW BESS, TOU + Peak Demand Charge, 64-Scenario OpenMP Sweep), Grid-Forming (GFM) Virtual Synchronous Machine (VSM) Inverter Frequency-Stability Solver (`v16`, 70% IBR + 100 MW AI Load, 15% Generation Trip, GFL Collapse vs GFM-VSM Grid-Code Stability, 64-Point `(H_v, D_v)` OpenMP Map), Backwards-Compatible C ABI v8 (`libnorthstar_grid.so`, 12 Symbols) + Zero-Dep Python `ctypes` SDK, Wide-Area Modal Stability & PSS Optimizer (`v13`), IEEE Std 738 DLR AC-OPF (`v14`), Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`), Three-Phase Unbalanced Distribution BFS & Rebalancing (`v12`), Predictor-Corrector CPF (`v9`), Two-Stage Stochastic AC-OPF (`CVaR_95`, `v10`), 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS State Estimation & +25-Sigma Cyber-Defense (`v7`), OTS (`v8`), N-1-1 Cascade (`v5`), 24h AC-SCUC + BESS (`v6`), SC-AC-OPF & RK4 Transient Stability** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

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
| `oracle/grid_v8_oracle.hpp` | **Frozen v8 External AI-DC Microgrid+BESS & GFM-VSM Stability Oracle** (`oracle/ORACLE_V8.sha256`: `c01f68c24a5447c2440ff262b96b5d6de3269611767d49dca697072db46c9ff8`). Independently verifies 24-hour nodal power balance (`< 1e-11 MW`), exact BESS SoC recurrence (`< 1e-11 MWh`), SoC/power bounds, zero simultaneous charge/discharge cheating, cyclic `E(24) >= E(0)`, gas ramp-rate limits, exact energy+demand cost & peak-grid-import audit, strict improvement over naive grid-only baseline (`>= 15%` cost, `>= 20%` peak), plus fine-step reference RK4 ODE verification (`< 1e-9 Hz`) of coupled synchronous + GFM-VSM dynamics (`f_nadir >= 59.50 Hz`, `|RoCoF| <= 1.0 Hz/s`) vs pure GFL low-inertia collapse (`< 59.20 Hz`). |
| `data/ieee_grids.hpp`, `grid_5000.hpp`, `grid_10000.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus**, **Synthetic-1000**, **Synthetic-5000**, and **Synthetic-10000** continental transmission systems + **IEEE-14-SC / IEEE-30-SC** + **100 MW AI Data-Center Microgrid**. |
| `solvers/v0..v14_*.hpp` | Dense & CSR Sparse NR, RCM Sparse LU + AVX2 (`10,000` buses in `1.78 s`), 4T N-1 Screener, SC-AC-OPF, RK4 Transient Stability, N-1-1 Cascade, 24h AC-SCUC, AC WLS Cyber-Defense (`v7`), OTS (`v8`), CPF (`v9`), Stochastic AC-OPF (`v10`), Hybrid AC/4T VSC-HVDC (`v11`), 3-Phase Distribution BFS & Rebalancing (`v12`), Modal/PSS (`v13`), and IEEE 738 DLR AC-OPF (`v14`). |
| `solvers/v15_microgrid_bess.hpp` | **AI Data-Center Microgrid & BESS Peak-Shaving Co-Optimizer**: 1D golden-section peak-cap search + inner dynamic programming (`M=65`) + exact ramp-polytope gas solver + continuous pairwise active-set BESS refinement (`0.00e+00 MW` power balance, `0.00e+00 MWh` SoC exactness, `-41.43%` cost, `-25.00%` peak) + 4-core OpenMP 64-scenario tariff/solar sensitivity sweep (`3.10x`, `64/64 PASS`). |
| `solvers/v16_gfm_vsm_stability.hpp` | **Grid-Forming (GFM) Virtual Synchronous Machine (VSM) Frequency-Stability Solver**: coupled 6-state synchronous + VSM swing/governor RK4 integrator (`dt=0.5 ms`, `6.63e-12 Hz` oracle match) proving pure GFL (`H_eff=1.2 s`) collapses to `57.23 Hz` (`3.75 Hz/s`) under a 15% trip while GFM-VSM (`H_v=5.0 s, D_v=25`) holds `59.69 Hz` (`0.726 Hz/s`) and settles cleanly + 4-core OpenMP 64-point `(H_v, D_v)` stability-map sweep (`2.08x`, `35/64` grid-code pass). |
| `cabi/northstar_grid_cabi.h` & `cabi/northstar_grid_cabi.cpp` | **Unified Backwards-Compatible C99/C11 ABI v8 (`lib/libnorthstar_grid.so`)** exporting all 10 v5+v6+v7 symbols + `ns_grid_microgrid_bess_100mw` and `ns_grid_gfm_vsm_stability` (`ns_grid_version() -> "8.0.0"`, `ns_grid_abi_version() -> 8`, **12 symbols**). |
| `python/northstar_grid/__init__.py`, `tests/test_cabi_v5..v8.py` | **Zero-Dependency Python `ctypes` SDK** & E2E verification tests proving 100% v5+v6+v7 backwards compatibility and all 12 v8 C ABI symbols against the frozen oracles. |
| `tests/test_v2_physics.cpp` .. `tests/test_v8_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3, 16 v4, 16 v5, 16 v6, 16 v7, and **18 v8 AI-DC Microgrid+BESS & GFM-VSM tests**). |
| `scripts/bench_grid*.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json`..`results/grid_v6_results.json`, `results/grid_v7_benchmarks.json`, and `results/grid_v8_benchmarks.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | **13-gate CI runner** (`OMP_WAIT_POLICY=PASSIVE`): 7 Frozen Oracle SHA-256 locks → v1–v8 ASan+UBSan adversarial tests → `lib/libnorthstar_grid.so` ABI v8 + v5/v6/v7/v8 Python SDK E2E → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2–v8 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html`. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v8.0.0 dashboard featuring v15 AI-DC Microgrid+BESS 24h dispatch, v16 GFM-VSM vs GFL frequency trajectory & 8×8 `(H_v, D_v)` heatmap, v13 Modal/PSS, v14 IEEE 738 DLR, 4T VSC-HVDC, 3-Phase Rebalancing, CPF, Stochastic OPF, 10,000-bus scaling, WLS, OTS, N-1-1, SCUC, and signed SHA-256 receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. AI Data-Center Microgrid & BESS Peak-Shaving Co-Optimizer (`v15_microgrid_bess`, Frozen v8 Oracle)

| System | Naive → Opt Daily Cost | Cost Savings | Peak Grid Import | Peak Reduction | Power Bal / SoC Err | 64-Scenario OpenMP Sweep | Frozen v8 Oracle |
|---|---|---:|---|---:|---:|---:|---|
| **AI-DC-100MW-Microgrid-BESS** | `$365,245.00` → **`$213,935.97`** | **-41.43%** | `100.00` → **`75.00 MW`** | **-25.00%** | `0.00e+00 MW` / `0.00e+00 MWh` | **3.10x** (`2137.9 → 689.4 ms`, `64/64 PASS`) | **PASS** |

### 2. Grid-Forming (GFM) Virtual Synchronous Machine (VSM) Stability (`v16_gfm_vsm_stability`, Frozen v8 Oracle)

| Control Mode (70% IBR, 15% Trip) | Inertia / Droop | Frequency Nadir | Peak `\|RoCoF\|` | Settled `f(10s)` | ODE Trajectory Err | Grid-Code Status | Frozen v8 Oracle |
|---|---|---:|---:|---:|---:|---|---|
| **Pure GFL (Low Inertia)** | `H_eff = 1.2 s`, `D_v = 0` | **`57.2279 Hz`** (`t=1.94s`) | `3.7500 Hz/s` | `58.7419 Hz` | `2.13e-14 Hz` | **COLLAPSE (`< 59.20 Hz`)** | **VERIFIED** |
| **GFM-VSM (Synthetic Inertia)** | `H_v = 5.0 s`, `D_v = 25.0` | **`59.6859 Hz`** (`t=2.04s`) | **`0.7258 Hz/s`** | **`59.7185 Hz`** | `6.63e-12 Hz` | **PASS (`>= 59.55 Hz`, `<= 1.0 Hz/s`)** | **PASS** |

- **64-Point `(H_v, D_v)` Stability-Map Sweep (4-Core OpenMP)**: `101.00 ms` (serial) → **`48.50 ms`** (**`2.08x`**), `35/64` operating points satisfy grid code, `max_nadir_diff = 0.00e+00 Hz`.

### 3. Unified Backwards-Compatible C ABI v8 (`lib/libnorthstar_grid.so`) & Python `ctypes` SDK

```python
from northstar_grid import NorthStarGrid

ng = NorthStarGrid()
print(ng.version(), ng.abi_version())          # "8.0.0", 8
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

### 4. Preserved v2.0.0 – v7.0.0 Suites (100% Verified)

- **Modal Stability & PSS Optimizer (`v13`)**: `Kundur-2Area-4Gen` (`zeta 0.54% → 32.54%`, `1.99x`) & `NewEngland-39Bus-10Gen` (`1.76% → 19.60%`, `3.12x`), eig residual `< 1e-12` (**Oracle v7: PASS**).
- **IEEE Std 738 DLR & AC-OPF (`v14`)**: `IEEE-14` (`-10.70%`), `IEEE-30` (`-13.04%`), `IEEE-118` (`-4.51%`), `Tc <= 75 °C`, `0` violations, AC Kirchhoff `< 1e-13 p.u.` (**Oracle v7: PASS**).
- **Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`)**: `150.0 MW` offshore wind → `100.0 MW` AI-DC, `ac_mis=1.49e-14`, `dc_mis=8.01e-14`, `conv_bal=1.02e-16` (**Oracle v6: PASS**).
- **Three-Phase Unbalanced Distribution (`v12`)**: `IEEE-37` (`VUF 2.54%→0.043%`, Loss `-69.5%`) & `IEEE-123` (`VUF 2.57%→0.029%`, Loss `-70.5%`) (**Oracle v6: PASS**).
- **CPF (`v9`)**, **Stochastic AC-OPF (`v10`, `S=5`)**, **10,000-Bus Continental AC Power Flow (`v2_rcm_sparse_pf`)**, **AC WLS Cyber-Defense (`v7`)**, **OTS (`v8`)**, **N-1-1 Cascade (`v5`)**, **24h AC-SCUC + BESS (`v6`)**, **SC-AC-OPF (`v3`)**, and **RK4 Transient Stability (`v4`)**.

---

## Reproducing All 13 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all seven frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`, `ORACLE_V4.sha256`, `ORACLE_V5.sha256`, `ORACLE_V6.sha256`, `ORACLE_V7.sha256`, `ORACLE_V8.sha256`), compiles and runs v1–v8 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, builds `lib/libnorthstar_grid.so` (ABI v8) and runs `tests/test_cabi_v5.py`..`tests/test_cabi_v8.py`, runs the 4-core v2–v8 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
