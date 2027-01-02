# NorthStar-Grid v10.0.0

**Hardware-Verified Exact AC-OPF Locational Marginal Pricing (LMP) & FTR Revenue Adequacy Engine (`v19`, IEEE-14 & IEEE-30 congested corridors, $\text{LMP}_i = \lambda_{\text{energy}} + \lambda_{\text{cong},i} + \lambda_{\text{loss},i}$, KKT stationarity `< 2e-13 $/MWh`, AC Kirchhoff `< 1e-14 p.u.`, positive FTR merchandising surplus `$109.76–$129.20/hr`, 64-Level OpenMP Sweep), IEC 60909 Symmetrical-Component 3-Phase Short-Circuit Fault & Breaker-Duty Analyzer (`v20`, IEEE-14 `56/56` & IEEE-30 `120/120` faults across `3PH/SLG/LL/DLG`, `||Y*Z - I||_inf <= 4.00e-15`, exact bolted-fault zero-voltage boundary `0.00e+00`, 64-Topology `7,680`-Fault OpenMP Sweep), Backwards-Compatible C ABI v10 (`libnorthstar_grid.so`, 16 Symbols) + Zero-Dep Python `ctypes` SDK, IEEE Std 519 Harmonics (`v17`), Cold-Load Black-Start (`v18`), AI-DC Microgrid+BESS (`v15`), GFM-VSM Stability (`v16`), Wide-Area Modal/PSS (`v13`), IEEE Std 738 DLR AC-OPF (`v14`), Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`), Three-Phase Unbalanced Distribution BFS & Rebalancing (`v12`), CPF (`v9`), Two-Stage Stochastic AC-OPF (`v10`), 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS Cyber-Defense (`v7`), OTS (`v8`), N-1-1 Cascade (`v5`), 24h AC-SCUC + BESS (`v6`), SC-AC-OPF & RK4 Transient Stability** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (`oracle/ORACLE.sha256`: `73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`, bit-exact since v1.0.0). |
| `oracle/grid_v3_oracle.hpp` .. `oracle/grid_v9_oracle.hpp` | **Frozen v3–v9 External FP64 Physics Oracles** (`ORACLE_V3.sha256`..`ORACLE_V9.sha256`): SCUC & N-1-1, WLS Cyber-Defense & OTS, CPF & Stochastic AC-OPF, VSC-HVDC & 3-Phase Distribution, Modal/PSS & IEEE 738 DLR, AI-DC Microgrid+BESS & GFM-VSM, and IEEE 519 Harmonics & Black-Start Restoration. |
| `oracle/grid_v10_oracle.hpp` | **Frozen v10 External AC-OPF LMP & IEC 60909 Short-Circuit Oracle** (`oracle/ORACLE_V10.sha256`: `23240eeb9589316d34967775e240c017dc5aef8987a5b1eac633b9d3f64b1b10`). Independently verifies exact AC Kirchhoff balance (`< 1e-11 p.u.`), independent $J_{\text{PF}}^T$ LMP decomposition (`< 1e-10 $/MWh`), generator KKT stationarity (`< 1e-6 $/MWh`), thermal complementary slackness, and non-negative FTR Merchandising Surplus (`>= -1e-6 $/hr`); independently builds $Y_{\text{bus}}^{(0,1,2)}$, verifies $\|Y_{\text{bus}}^{(s)} Z_{\text{bus}}^{(s)} - I\|_\infty < 1e-12$, checks all 4 Fortescue fault types (`3PH, SLG, LL, DLG`) to `< 1e-11 p.u.` with exact bolted-fault zero-voltage boundaries, and verifies IEC 60909 circuit-breaker interrupting margins. |
| `data/ieee_grids.hpp`, `grid_5000.hpp`, `grid_10000.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus**, **Synthetic-1000**, **Synthetic-5000**, and **Synthetic-10000** continental transmission systems + **IEEE-14-SC / IEEE-30-SC** + **100 MW AI Data-Center Microgrid**. |
| `solvers/v0..v18_*.hpp` | Dense & CSR Sparse NR, RCM Sparse LU + AVX2 (`10,000` buses), 4T N-1 Screener, SC-AC-OPF, RK4 Transient Stability, N-1-1 Cascade, 24h AC-SCUC, AC WLS Cyber-Defense (`v7`), OTS (`v8`), CPF (`v9`), Stochastic AC-OPF (`v10`), Hybrid AC/4T VSC-HVDC (`v11`), 3-Phase Distribution (`v12`), Modal/PSS (`v13`), IEEE 738 DLR AC-OPF (`v14`), AI-DC Microgrid+BESS (`v15`), GFM-VSM (`v16`), IEEE 519 Harmonics (`v17`), and Cold-Load Black-Start (`v18`). |
| `solvers/v19_ac_opf_lmp.hpp` | **Exact AC-OPF LMP Decomposition & FTR Revenue Adequacy Solver**: SQP / active-set Newton AC-OPF solver for congested IEEE-14 & IEEE-30 corridors computing exact nodal $\text{LMP}_i = \lambda_{\text{energy}} + \lambda_{\text{cong},i} + \lambda_{\text{loss},i}$ (`KKT <= 1.78e-13 $/MWh`, `AC <= 8.05e-15 p.u.`, positive FTR merchandising surplus) + 4-core OpenMP 64-load-level LMP price-duration sweep (`2.19x`, `64/64 PASS`). |
| `solvers/v20_short_circuit_faults.hpp` | **IEC 60909 Symmetrical-Component 3-Phase Short-Circuit & Breaker-Duty Analyzer**: exact FP64 complex Gauss-Jordan $Z_{\text{bus}}^{(0,1,2)}$ builder (`||Y*Z - I||_inf <= 4.00e-15`), solving all 4 fault types (`3PH, SLG, LL, DLG`) at every bus on IEEE-14 (`56/56`) & IEEE-30 (`120/120`), exact ABC phase voltage/current reconstruction (`0.00e+00` error), breaker interrupting duty/margin checks + 4-core OpenMP 64-topology (`7,680`-fault) sweep (`1.69x`, `64/64 PASS`). |
| `cabi/northstar_grid_cabi.h` & `cabi/northstar_grid_cabi.cpp` | **Unified Backwards-Compatible C99/C11 ABI v10 (`lib/libnorthstar_grid.so`)** exporting all 14 v5–v9 symbols + `ns_grid_lmp_opf_ieee30` and `ns_grid_short_circuit_ieee30` (`ns_grid_version() -> "10.0.0"`, `ns_grid_abi_version() -> 10`, **16 symbols**). |
| `python/northstar_grid/__init__.py`, `tests/test_cabi_v5..v10.py` | **Zero-Dependency Python `ctypes` SDK** & E2E verification tests proving 100% v5–v9 backwards compatibility and all 16 v10 C ABI symbols against the frozen oracles. |
| `tests/test_v2_physics.cpp` .. `tests/test_v10_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3, 16 v4, 16 v5, 16 v6, 16 v7, 18 v8, 18 v9, and **20 v10 AC-OPF LMP & IEC 60909 Short-Circuit tests**). |
| `scripts/bench_grid*.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json`..`results/grid_v6_results.json` and `results/grid_v7_benchmarks.json`..`results/grid_v10_benchmarks.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | **15-gate CI runner** (`OMP_WAIT_POLICY=PASSIVE`): 9 Frozen Oracle SHA-256 locks → v1–v10 ASan+UBSan adversarial tests → `lib/libnorthstar_grid.so` ABI v10 + v5–v10 Python SDK E2E → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2–v10 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html`. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v10.0.0 dashboard featuring v19 IEEE-30 nodal LMP decomposition, v20 IEC 60909 3-phase short-circuit & breaker duty charts, v17 Harmonics, v18 Black-Start, v15 Microgrid+BESS, v16 GFM-VSM, v13 Modal/PSS, v14 DLR, HVDC, 3-Phase Rebalancing, CPF, Stochastic OPF, 10,000-bus scaling, WLS, OTS, N-1-1, SCUC, and signed SHA-256 receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. Exact AC-OPF LMP Decomposition & FTR Revenue Adequacy (`v19_ac_opf_lmp`, Frozen v10 Oracle)

| Grid | Total Cost | Reference $\lambda_E$ | Nodal LMP Range (Spread) | Binding Corridors | FTR Merchandising Surplus | KKT Stationarity | AC Kirchhoff Residual | Runtime | Frozen v10 Oracle |
|---|---:|---:|---|---:|---:|---:|---:|---:|---|
| **IEEE-14-Congested-LMP** | `$5,815.84/hr` | `$22.15/MWh` | `$21.14–$23.18/MWh` (`$2.04`) | `1` | **`$129.20/hr`** (`>= 0`) | **`1.67e-13 $/MWh`** | **`4.50e-15 p.u.`** | `2.39 ms` | **PASS** |
| **IEEE-30-Congested-LMP** | `$5,428.21/hr` | `$20.97/MWh` | `$20.44–$22.77/MWh` (`$2.34`) | `2` | **`$109.76/hr`** (`>= 0`) | **`1.78e-13 $/MWh`** | **`8.05e-15 p.u.`** | `5.95 ms` | **PASS** |

- **64-Load-Level IEEE-30 LMP Price-Duration Sweep (4-Core OpenMP)**: `360.66 ms` (serial) → **`164.42 ms`** (**`2.19x`**), `64/64` oracle PASS, `max_lmp_diff = 0.00e+00 $/MWh`.

### 2. IEC 60909 Symmetrical-Component 3-Phase Short-Circuit & Breaker Duty (`v20_short_circuit_faults`, Frozen v10 Oracle)

| Grid | Faults Verified (`3PH/SLG/LL/DLG`) | Peak Symmetrical Fault $I''_k$ | Peak Breaker Duty | Min Breaker Margin | Matrix Inverse `\|\|Y*Z - I\|\|_inf` | ABC Phase V Error | Violations | Runtime | Frozen v10 Oracle |
|---|---:|---|---:|---:|---:|---:|---:|---:|---|
| **IEEE-14-IEC60909-Faults** | **`56 / 56 PASS`** | `8.17 kA` (Bus 1, DLG) | `25.95%` | `18.83 kA` | **`9.87e-16`** | **`0.00e+00 p.u.`** | **`0`** | `0.04 ms` | **PASS** |
| **IEEE-30-IEC60909-Faults** | **`120 / 120 PASS`** | `8.80 kA` (Bus 1, 3PH) | `32.76%` | `16.81 kA` | **`4.00e-15`** | **`0.00e+00 p.u.`** | **`0`** | `0.17 ms` | **PASS** |

- **64-Topology IEEE-30 Fault Sweep (`7,680` Faults, 4-Core OpenMP)**: `9.93 ms` (serial) → **`5.87 ms`** (**`1.69x`**), `64/64` oracle PASS, `max_ka_diff = 0.00e+00 kA`.

### 3. Unified Backwards-Compatible C ABI v10 (`lib/libnorthstar_grid.so`) & Python `ctypes` SDK

```python
from northstar_grid import NorthStarGrid

ng = NorthStarGrid()
print(ng.version(), ng.abi_version())          # "10.0.0", 10
lmp = ng.lmp_opf_ieee30()                      # Cost=$5428.21/hr, LMP=$20.44..$22.77/MWh, FTR=$109.76/hr, KKT=1.78e-13, Oracle v10=PASS
sc = ng.short_circuit_ieee30()                 # 120/120 faults, Max I''k=8.80 kA (Bus 1 3PH), Duty=32.76%, ||YZ-I||=4.00e-15, Oracle v10=PASS
harm = ng.harmonic_thd_ieee30()                # THD 8.452%->0.725% (-91.4%), viol 21->0, res=1.55e-17, Oracle v9=PASS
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

### 4. Preserved v2.0.0 – v9.0.0 Suites (100% Verified)

- **IEEE 519 Harmonics (`v17`)** & **Cold-Load Black-Start (`v18`)**: `THD 8.452% → 0.725%` (`21 → 0` violations); IEEE-14 `6/6` & IEEE-30 `8/8` restoration (`100%` critical load, `0` trips) (**Oracle v9: PASS**).
- **AI-DC Microgrid & BESS (`v15`)** & **GFM-VSM Stability (`v16`)**: `-41.43%` cost, `-25.00%` peak; GFL `57.23 Hz` collapse vs GFM-VSM `59.69 Hz` (**Oracle v8: PASS**).
- **Modal Stability & PSS (`v13`)** & **IEEE Std 738 DLR AC-OPF (`v14`)**: `Kundur` `zeta 0.54% → 32.54%`; `IEEE-30` DLR `-13.04%` (**Oracle v7: PASS**).
- **Hybrid AC / 4-Terminal ±500 kV VSC-HVDC (`v11`)** & **Three-Phase Distribution (`v12`)**: `150 MW` wind → `100 MW` AI-DC; `IEEE-123` `VUF 2.57% → 0.029%` (**Oracle v6: PASS**).
- **CPF (`v9`)**, **Stochastic AC-OPF (`v10`, `S=5`)**, **10,000-Bus Continental AC Power Flow (`v2_rcm_sparse_pf`)**, **AC WLS Cyber-Defense (`v7`)**, **OTS (`v8`)**, **N-1-1 Cascade (`v5`)**, **24h AC-SCUC + BESS (`v6`)**, **SC-AC-OPF (`v3`)**, and **RK4 Transient Stability (`v4`)**.

---

## Reproducing All 15 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all nine frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`..`ORACLE_V10.sha256`), compiles and runs v1–v10 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, builds `lib/libnorthstar_grid.so` (ABI v10) and runs `tests/test_cabi_v5.py`..`tests/test_cabi_v10.py`, runs the 4-core v2–v10 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
