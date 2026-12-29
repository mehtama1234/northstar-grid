# NorthStar-Grid v6.0.0

**Hardware-Verified Hybrid AC / 4-Terminal ±500 kV VSC-HVDC Power Flow (`v11`), Three-Phase Unbalanced Distribution Backward-Forward Sweep & Phase-Rebalancing Optimizer (`v12`, 37-Node & 123-Node), Backwards-Compatible C ABI v6 (`libnorthstar_grid.so`, 8 Symbols) + Zero-Dep Python `ctypes` SDK, Predictor-Corrector Continuation Power Flow (CPF) P-V Nose Curve & Voltage Collapse Margin (`v9`), Two-Stage Stochastic Multi-Scenario AC-OPF (`CVaR_95`, `v10`), 10,000-Bus Continental AC Power Flow (RCM Sparse LU), AC WLS State Estimation & +25-Sigma Cyber-Attack Defense (`v7`), Optimal Transmission Switching (`v8`), 4-Core OpenMP N-1-1 Cascading Blackout Resilience (`v5`), 24-Hour AC-SCUC with Wind/Solar & 100 MW AI Data-Center BESS Co-Optimization (`v6`), N-1 SC-AC-OPF & RK4 Transient Stability Engine** (C++20, AVX2+FMA, 4-Core OpenMP) built under the **No Self-Grading Contract**.

---

## Architecture & File Layout

| Path | Role |
|---|---|
| `oracle/ac_powerflow_oracle.hpp` | **Frozen v1 External FP64 Physics Oracle** (SHA-256 locked in `oracle/ORACLE.sha256`, bit-exact since v1.0.0). Independently constructs dense `Y_bus`, computes exact nonlinear Kirchhoff `P_calc/Q_calc`, verifies `max(|ΔP|, |ΔQ|) < 1e-8 p.u.`, bus voltage bounds `[0.95, 1.05] p.u.`, generator `P/Q` bounds, branch thermal MVA limits `S_ij <= S_max`, and generation cost (`$/hr`). |
| `oracle/ORACLE.sha256` | Immutable v1 oracle SHA-256 lock (`73d719ff33540bf69e118c8ae19b32ad7d0014e302192e270a2120e51a7236c3`), verified bit-exact on every CI run. |
| `oracle/grid_v3_oracle.hpp` | **Frozen v3 External SCUC & N-1-1 Cascade Oracle** (SHA-256 locked in `oracle/ORACLE_V3.sha256`: `3b27af375e012967c20f128511b6de388bd0fafcf0bfdf2236df82b2965c2d16`). |
| `oracle/grid_v4_oracle.hpp` | **Frozen v4 External WLS State-Estimation, Cyber-Attack & OTS Oracle** (SHA-256 locked in `oracle/ORACLE_V4.sha256`: `3f0736b7882790c224fbe3331e0ef530cd722902b5299fd8d2f47c64bf794240`). |
| `oracle/grid_v5_oracle.hpp` | **Frozen v5 External CPF Voltage-Stability & Stochastic AC-OPF Oracle** (SHA-256 locked in `oracle/ORACLE_V5.sha256`: `17228515e9b4ceb12a1148f991733c0b854391075bff7ecbecc4eeda01677f4e`). |
| `oracle/grid_v6_oracle.hpp` | **Frozen v6 External Hybrid VSC-HVDC & 3-Phase Distribution Oracle** (SHA-256 locked in `oracle/ORACLE_V6.sha256`: `def980f62a77d24c2a4d779d542db8ed2b3a30b4f69d5dfe9524b4359422ec08`). Independently verifies AC Kirchhoff (`< 1e-10 p.u.` via frozen v1 `Y_bus`), DC nodal Kirchhoff `||P_dc - V_dc * (G_dc * V_dc)||_inf < 1e-11 p.u.`, VSC quadratic loss model & active-power conservation `|P_ac_conv + P_dc_conv + P_loss_conv| < 1e-11 p.u.`, converter MVA limits, DC voltage bounds `[0.95, 1.05] p.u.`, exact 3×3 mutually-coupled complex phase Kirchhoff (`< 1e-10 p.u.`), phase voltage bounds `[0.95, 1.05] p.u.`, and exact Fortescue symmetrical-components IEC VUF (`|V_neg| / |V_pos| * 100%`). |
| `data/ieee_grids.hpp`, `grid_5000.hpp`, `grid_10000.hpp` | Verified **IEEE 14 / 30 / 57 / 118 / 300-bus**, **Synthetic-1000**, **Synthetic-5000**, and **Synthetic-10000** continental transmission systems + **IEEE-14-SC / IEEE-30-SC** + **100 MW AI Data-Center Microgrid** with **4-hour (400 MWh) BESS**. |
| `solvers/v0..v10_*.hpp` | Dense & CSR Sparse NR, RCM Sparse LU + AVX2 (`10,000` buses in `1.78 s`), 4T N-1 Screener, SC-AC-OPF, RK4 Transient Stability, N-1-1 Cascade, 24h AC-SCUC, AC WLS Cyber-Defense (`v7`), OTS Braess-Relief (`v8`), CPF Voltage-Collapse (`v9`), and Two-Stage Stochastic AC-OPF (`v10`). |
| `solvers/v11_hvdc_ac_hybrid.hpp` | **Sequential/Unified Hybrid AC / 4-Terminal ±500 kV VSC-HVDC Power Flow Solver** coupling `IEEE-30` with a 4-terminal ±500 kV meshed HVDC overlay delivering **150 MW offshore wind** directly to an **AI Data-Center substation** (`< 1e-12 p.u.` AC & DC Kirchhoff mismatch + exact VSC loss conservation, 100% verified by frozen v6 oracle). |
| `solvers/v12_three_phase_dist.hpp` | **Three-Phase Unbalanced Distribution Feeder BFS & Phase-Rebalancing Optimizer** (`37`-node & `123`-node mutually-coupled Carson-impedance feeders with unbalanced EV + AI-rack loads): solves 3-phase power flow to `< 1e-12 p.u.` and optimizes lateral/node phase assignments to slash peak Fortescue IEC `VUF` from `> 2.5%` down to `< 0.05%` (`<= 2.0%` IEC limit) and cut 3-phase losses by `~70%`. |
| `cabi/northstar_grid_cabi.h` & `cabi/northstar_grid_cabi.cpp` | **Unified Backwards-Compatible C99/C11 ABI v6 (`lib/libnorthstar_grid.so`)** exporting all 6 v5 symbols + `ns_grid_hvdc_hybrid_ieee30` and `ns_grid_3phase_rebalance_123` (`ns_grid_version() -> "6.0.0"`, `ns_grid_abi_version() -> 6`). |
| `python/northstar_grid/__init__.py`, `tests/test_cabi_v5.py`, `tests/test_cabi_v6.py` | **Zero-Dependency Python `ctypes` SDK** & E2E verification tests proving 100% v5 backwards compatibility and all 8 v6 C ABI symbols against the frozen oracles. |
| `tests/test_v2_physics.cpp` .. `tests/test_v6_oracle.cpp` | Adversarial ASan+UBSan unit test suites (`test_oracle.cpp`, `test_v2_physics.cpp`, 16 v3 tests, 16 v4 tests, 16 v5 tests, and **16 v6 HVDC-AC & 3-Phase Distribution tests**). |
| `scripts/bench_grid*.cpp` | 4-core hardware benchmark suites emitting `results/grid_v2_results.json` through `results/grid_v6_results.json` (`measured_on_silicon: true`, `gpu_measured: false`). |
| `scripts/run_all_gates.sh` | **11-gate CI runner**: Frozen v1+v3+v4+v5+v6 Oracle SHA-256 locks → v1–v6 ASan+UBSan adversarial tests → `lib/libnorthstar_grid.so` build + v5 & v6 Python SDK E2E tests → zero-warning `-Werror` AVX2+OpenMP release builds → 4T v2–v6 benchmarks & oracle verification → SHA-256 signed `results/grid_receipt.json` → Zero-CDN `site/index.html` rebuild. |
| `site/index.html` | Self-contained **Zero-CDN** interactive v6.0.0 dashboard featuring 4-Terminal ±500 kV VSC-HVDC overlay, 3-Phase Rebalancing VUF/Loss charts, CPF P-V nose curves, Stochastic AC-OPF `CVaR_95`, 10,000-bus scaling, WLS cyber-defense, OTS, N-1-1, SCUC, and signed SHA-256 receipt. |

---

## Verified 4-Core Silicon Results (`OMP_NUM_THREADS=4`, `measured_on_silicon: true`, `gpu_measured: false`)

### 1. Hybrid AC / 4-Terminal ±500 kV VSC-HVDC Overlay (`v11_hvdc_ac_hybrid`, Frozen v6 Oracle)

| System | Offshore Wind → AI-DC | `V_dc` Range (p.u.) | Max VSC Load | DC / VSC Loss | AC Mis (p.u.) | DC Mis (p.u.) | VSC Bal Err (p.u.) | Runtime | Frozen v6 Oracle |
|---|---|---|---|---|---:|---:|---:|---:|---|
| **IEEE-30 + 4T ±500 kV VSC-HVDC** | **150.0 MW → 100.0 MW** | `[1.0000, 1.0094]` | **83.7%** | `1.31 / 3.47 MW` | `1.49e-14` | `8.01e-14` | `1.02e-16` | **0.293 ms** | **PASS** |

### 2. Three-Phase Unbalanced Distribution BFS & Phase-Rebalancing (`v12_three_phase_dist`, Frozen v6 Oracle)

| Feeder (Mutually-Coupled 3×3) | Nodes / Lines | Rephased | Peak IEC VUF Before → After | 3-Phase Loss Before → After | `V_min` Before → After | 3-Phase Mis (p.u.) | Runtime | Frozen v6 Oracle |
|---|---:|---:|---|---|---|---:|---:|---|
| **IEEE-37-Unbalanced-EV-AI** | 37 / 36 | 29 / 36 | `2.539%` → **0.043%** (**-98.3%**) | `95.82` → **29.27 kW** (**-69.5%**) | `0.9540` → **1.0202** | `3.88e-14` | **8.52 ms** | **PASS (IEC ≤ 2%)** |
| **IEEE-123-Unbalanced-EV-AI** | 123 / 122 | 104 / 122 | `2.572%` → **0.029%** (**-98.9%**) | `135.67` → **40.06 kW** (**-70.5%**) | `0.9538` → **1.0201** | `1.03e-13` | **90.67 ms** | **PASS (IEC ≤ 2%)** |

### 3. Unified Backwards-Compatible C ABI v6 (`lib/libnorthstar_grid.so`) & Python `ctypes` SDK

```python
from northstar_grid import NorthStarGrid

ng = NorthStarGrid()
print(ng.version(), ng.abi_version())          # "6.0.0", 6
hvdc = ng.hvdc_hybrid_ieee30()                 # 150 MW Wind -> 100 MW AI-DC, ac_mis=1.49e-14, Oracle v6=PASS
dist = ng.three_phase_rebalance_123()          # VUF 2.572%->0.029%, Loss -70.5%, mis=1.03e-13, Oracle v6=PASS
pf30 = ng.solve_ieee30()                       # mis=1.37e-14 p.u., Oracle v1=PASS
pf1000 = ng.solve_rcm_1000()                   # BW 880->26, mis=8.11e-14 p.u., Oracle v1=PASS
cpf30 = ng.cpf_margin_ieee30()                 # lambda_max=3.0136, +490.11 MW, Oracle v5=PASS
wls30 = ng.wls_cyber_check_ieee30(25.0)        # J 567.4->128.1, exact localized, Oracle v4=PASS
```

### 4. Preserved v2.0.0, v3.0.0, v4.0.0 & v5.0.0 Suites (100% Verified)

- **Continuation Power Flow (`v9`)**: `IEEE-14` (`lambda_max=4.5442`, `+917.94 MW`, `1.34 ms`), `IEEE-30` (`lambda_max=3.0136`, `+490.11 MW`, `5.12 ms`), `IEEE-57` (`lambda_max=10.7380`, `+6,038.80 MW`, `41.12 ms`), all `< 1e-12 p.u.` & beyond-nose SINGULAR (**Oracle v5: PASS**).
- **Two-Stage Stochastic Multi-Scenario AC-OPF (`v10`, `S=5`)**: `E[Cost]` \$5,973.15 → **\$5,924.47/hr (-0.82%)**, `CVaR_95` \$7,247.25 → **\$6,815.25/hr (-5.96%)**, `6/6` scenarios PASS, `0` violations (**Oracle v1+v5: PASS**).
- **10,000-Bus Continental AC Power Flow (`v2_rcm_sparse_pf`)**: `Synthetic-10000` (10,000B/14,799E/500G), BW `1,989 -> 26` (**76.5x**), **1.78 s**, `mis = 9.22e-14 p.u.`, **Oracle v1: PASS**.
- **5,000-Bus Continental AC Power Flow**: `Synthetic-5000`, BW `1,233 -> 26` (**47.4x**), **687.8 ms** (**5.93x vs v1**), `mis = 6.89e-14 p.u.`, **Oracle v1: PASS**.
- **AC WLS State Estimation & +25-Sigma Cyber-Defense (`v7`)**: `IEEE-30` (`J: 567.4 -> 128.1`, `2.56 ms`) & `IEEE-118` (`J: 1083.6 -> 555.1`, `135.2 ms`), **100% exact meter localization (Oracle v4: PASS)**.
- **Optimal Transmission Switching (`v8`)**: `IEEE-14-OTS` (**-34.32%**) & `IEEE-30-OTS` (**-37.28%**), connected & **Oracle v1+v4: PASS**.
- **N-1-1 Cascading Blackout (`v5`)**: `IEEE-30` (`117/117`) & `IEEE-57` (`117/117`) surviving pairs verified (**Oracle v1+v3: PASS**).
- **24-Hour AC-SCUC + Wind/Solar + BESS (`v6`)**: \$190,983.33 → **\$166,577.03** (**-12.78%**), **24/24 hours PASS**.
- **N-1 SC-AC-OPF (`v3`)**, **RK4 Transient Stability (`v4`, CCT 0.1656 s / 0.2254 s)** & **24h AI DC Microgrid (`-2.08%`, 24/24 PASS)**.

---

## Reproducing All 11 Verification Gates

```bash
./scripts/run_all_gates.sh
```

Verifies all five frozen oracle SHA-256 locks (`ORACLE.sha256`, `ORACLE_V3.sha256`, `ORACLE_V4.sha256`, `ORACLE_V5.sha256`, `ORACLE_V6.sha256`), compiles and runs v1–v6 adversarial tests under ASan+UBSan with `-Wall -Wextra -Werror`, builds `lib/libnorthstar_grid.so` (ABI v6) and runs both `tests/test_cabi_v5.py` and `tests/test_cabi_v6.py`, runs the 4-core v2–v6 release benchmarks, signs `results/grid_receipt.json`, and regenerates the Zero-CDN `site/index.html` dashboard.
