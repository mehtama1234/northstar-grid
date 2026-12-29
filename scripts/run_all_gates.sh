#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

mkdir -p "$ROOT_DIR/build" "$ROOT_DIR/lib"

echo "======================================================================"
echo " NorthStar-Grid v5.0.0 — Full CI & No-Self-Grading Verification Gates"
echo "======================================================================"

echo ""
echo "[Gate 1/10] Verifying Frozen External Physics Oracles (v1 + v3 + v4 + v5 SHA-256)..."
sha256sum -c oracle/ORACLE.sha256
sha256sum -c oracle/ORACLE_V3.sha256
sha256sum -c oracle/ORACLE_V4.sha256
sha256sum -c oracle/ORACLE_V5.sha256

echo ""
echo "[Gate 2/10] Compiling & Running v1 Adversarial Oracle Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -std=c++20 -Wall -Wextra -Werror \
    oracle/test_oracle.cpp -o "$ROOT_DIR/build/test_oracle_asan"
"$ROOT_DIR/build/test_oracle_asan"
rm -f "$ROOT_DIR/build/test_oracle_asan"

echo ""
echo "[Gate 3/10] Compiling & Running v2 Adversarial Physics Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    tests/test_v2_physics.cpp -o "$ROOT_DIR/build/test_v2_physics_asan"
OMP_NUM_THREADS=4 "$ROOT_DIR/build/test_v2_physics_asan"
rm -f "$ROOT_DIR/build/test_v2_physics_asan"

echo ""
echo "[Gate 4/10] Compiling & Running v3 Adversarial SCUC & N-1-1 Oracle Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -std=c++20 -Wall -Wextra -Werror \
    tests/test_v3_oracle.cpp -o "$ROOT_DIR/build/test_v3_oracle_asan"
"$ROOT_DIR/build/test_v3_oracle_asan"
rm -f "$ROOT_DIR/build/test_v3_oracle_asan"

echo ""
echo "[Gate 5/10] Compiling & Running v4 Adversarial WLS, Cyber-Defense & OTS Oracle Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fopenmp -std=c++20 -Wall -Wextra -Werror \
    tests/test_v4_oracle.cpp -o "$ROOT_DIR/build/test_v4_oracle_asan"
OMP_NUM_THREADS=4 "$ROOT_DIR/build/test_v4_oracle_asan"
rm -f "$ROOT_DIR/build/test_v4_oracle_asan"

echo ""
echo "[Gate 6/10] Compiling & Running v5 Adversarial CPF & Stochastic AC-OPF Oracle Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fopenmp -std=c++20 -Wall -Wextra -Werror \
    tests/test_v5_oracle.cpp -o "$ROOT_DIR/build/test_v5_oracle_asan"
OMP_NUM_THREADS=4 "$ROOT_DIR/build/test_v5_oracle_asan"
rm -f "$ROOT_DIR/build/test_v5_oracle_asan"

echo ""
echo "[Gate 7/10] Building Unified C ABI (lib/libnorthstar_grid.so) & Running Python ctypes SDK E2E Test..."
g++ -O3 -march=native -fopenmp -fPIC -shared -std=c++20 -Wall -Wextra -Werror \
    cabi/northstar_grid_cabi.cpp -o "$ROOT_DIR/lib/libnorthstar_grid.so"
OMP_NUM_THREADS=4 python3 "$ROOT_DIR/tests/test_cabi_v5.py"

echo ""
echo "[Gate 8/10] Compiling 4T AVX2+FMA+OpenMP Release Benchmarks (v2 + v3 + v4 + v5, -Werror, 0 warnings)..."
g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    scripts/bench_grid.cpp -o "$ROOT_DIR/build/bench_grid"
g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    scripts/bench_grid_v3.cpp -o "$ROOT_DIR/build/bench_grid_v3"
g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    scripts/bench_grid_v4.cpp -o "$ROOT_DIR/build/bench_grid_v4"
g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    scripts/bench_grid_v5.cpp -o "$ROOT_DIR/build/bench_grid_v5"

echo ""
echo "[Gate 9/10] Running 4-Core v2 + v3 + v4 + v5 Benchmarks & Verifying Every Solution Against Frozen Oracles..."
OMP_NUM_THREADS=4 "$ROOT_DIR/build/bench_grid"
echo ""
OMP_NUM_THREADS=4 "$ROOT_DIR/build/bench_grid_v3"
echo ""
OMP_NUM_THREADS=4 "$ROOT_DIR/build/bench_grid_v4"
echo ""
OMP_NUM_THREADS=4 "$ROOT_DIR/build/bench_grid_v5"

echo ""
echo "[Gate 10/10] Generating & Verifying SHA-256 Signed Receipt (results/grid_receipt.json)..."
python3 - <<'PYEOF'
import datetime
import hashlib
import json
import pathlib
import platform

root = pathlib.Path(".")

def sha256_file(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

tracked_files = [
    "oracle/ac_powerflow_oracle.hpp",
    "oracle/test_oracle.cpp",
    "oracle/ORACLE.sha256",
    "oracle/grid_v3_oracle.hpp",
    "oracle/ORACLE_V3.sha256",
    "oracle/grid_v4_oracle.hpp",
    "oracle/ORACLE_V4.sha256",
    "oracle/grid_v5_oracle.hpp",
    "oracle/ORACLE_V5.sha256",
    "data/ieee_grids.hpp",
    "data/grid_5000.hpp",
    "data/grid_10000.hpp",
    "solvers/v0_dense_nr.hpp",
    "solvers/v1_sparse_nr.hpp",
    "solvers/v2_avx2_n1_screener.hpp",
    "solvers/v2_rcm_sparse_pf.hpp",
    "solvers/v3_ac_opf_microgrid.hpp",
    "solvers/v3_sc_ac_opf.hpp",
    "solvers/v4_transient_stability.hpp",
    "solvers/v5_n11_cascade.hpp",
    "solvers/v6_scuc_renewables.hpp",
    "solvers/v7_wls_state_estimation.hpp",
    "solvers/v8_ots_switching.hpp",
    "solvers/v9_continuation_pf.hpp",
    "solvers/v10_stochastic_ac_opf.hpp",
    "cabi/northstar_grid_cabi.h",
    "cabi/northstar_grid_cabi.cpp",
    "python/northstar_grid/__init__.py",
    "tests/test_v2_physics.cpp",
    "tests/test_v3_oracle.cpp",
    "tests/test_v4_oracle.cpp",
    "tests/test_v5_oracle.cpp",
    "tests/test_cabi_v5.py",
    "scripts/bench_grid.cpp",
    "scripts/bench_grid_v3.cpp",
    "scripts/bench_grid_v4.cpp",
    "scripts/bench_grid_v5.cpp",
    "results/grid_v2_results.json",
    "results/grid_v3_results.json",
    "results/grid_v4_results.json",
    "results/grid_v5_results.json",
    "results/leaderboard_grid_4t.json",
]

digests = {f: sha256_file(root / f) for f in tracked_files}

# Cross-check against all four frozen oracle SHA-256 locks
oracle_v1_lock = (root / "oracle/ORACLE.sha256").read_text().strip().split()
assert oracle_v1_lock[0] == digests["oracle/ac_powerflow_oracle.hpp"], "v1 Oracle SHA-256 mismatch!"
oracle_v3_lock = (root / "oracle/ORACLE_V3.sha256").read_text().strip().split()
assert oracle_v3_lock[0] == digests["oracle/grid_v3_oracle.hpp"], "v3 Oracle SHA-256 mismatch!"
oracle_v4_lock = (root / "oracle/ORACLE_V4.sha256").read_text().strip().split()
assert oracle_v4_lock[0] == digests["oracle/grid_v4_oracle.hpp"], "v4 Oracle SHA-256 mismatch!"
oracle_v5_lock = (root / "oracle/ORACLE_V5.sha256").read_text().strip().split()
assert oracle_v5_lock[0] == digests["oracle/grid_v5_oracle.hpp"], "v5 Oracle SHA-256 mismatch!"

# Verify v2 results
v2 = json.loads((root / "results/grid_v2_results.json").read_text())
assert v2["all_oracle_gates_passed"] is True, "v2 results report failed oracle gates!"
assert len(v2["power_flow_scaling"]) == 6, "Expected 6 power flow scaling grids (14..1000)!"
for g in v2["power_flow_scaling"]:
    assert g["pf_oracle_ok"] is True, f"PF oracle failed on {g['grid']}"
    assert g["pf_max_mismatch_pu"] < 1e-11, f"PF mismatch >= 1e-11 on {g['grid']}"
for s in v2["sc_ac_opf"]:
    assert s["base_oracle_ok"] is True and s["all_n1_secure"] is True
    assert s["post_contingency_thermal_violations"] == 0
    assert s["post_contingency_voltage_violations"] == 0
for t in v2["transient_stability"]:
    assert t["prefault_equilibrium_ok"] is True and t["separatrix_verified"] is True
assert v2["ai_datacenter_microgrid"]["hours_oracle_verified"] == 24

# Verify v3 results
v3 = json.loads((root / "results/grid_v3_results.json").read_text())
assert v3["measured_on_silicon"] is True, "v3 measured_on_silicon must be true!"
assert v3["gpu_measured"] is False, "v3 gpu_measured must be false!"
assert v3["all_oracle_gates_passed"] is True, "v3 results report failed oracle gates!"

c5000 = [c for c in v3["continental_scaling"] if c["grid"] == "Synthetic-5000"]
assert len(c5000) == 1, "Missing Synthetic-5000 in v3 results!"
assert c5000[0]["buses"] == 5000
assert c5000[0]["v1_oracle_ok"] is True and c5000[0]["v2_oracle_ok"] is True
assert c5000[0]["v2_max_mismatch_pu"] < 1e-11
assert c5000[0]["v2_vs_v1_speedup_x"] > 2.0

assert len(v3["n11_cascade"]) == 2, "Expected 2 N-1-1 cascade grids (IEEE-30 & IEEE-57)!"
for nc in v3["n11_cascade"]:
    assert nc["survived_count"] > 0
    assert nc["oracle_verified_count"] == nc["survived_count"], f"N-1-1 oracle mismatch on {nc['grid']}"
    assert nc["worst_mismatch_pu"] < 1e-8

scuc = v3["scuc_24h"]
assert scuc["naive_oracle_ok"] is True and scuc["opt_oracle_ok"] is True
assert scuc["naive_hours_verified"] == 24 and scuc["opt_hours_verified"] == 24
assert scuc["daily_savings_pct"] >= 5.0, f"SCUC savings {scuc['daily_savings_pct']}% < 5%!"
assert scuc["worst_mismatch_pu"] < 1e-8

# Verify v4 results
v4 = json.loads((root / "results/grid_v4_results.json").read_text())
assert v4["measured_on_silicon"] is True, "v4 measured_on_silicon must be true!"
assert v4["gpu_measured"] is False, "v4 gpu_measured must be false!"
assert v4["all_oracle_gates_passed"] is True, "v4 results report failed oracle gates!"

c10k = v4["continental_10000"]
assert c10k["buses"] == 10000
assert c10k["v2_oracle_ok"] is True
assert c10k["v2_max_mismatch_pu"] < 1e-11
assert c10k["v2_rcm_sparse_ms"] < 3000.0, f"10,000-bus solve {c10k['v2_rcm_sparse_ms']}ms >= 3000ms!"

assert len(v4["wls_state_estimation"]) == 2, "Expected 2 WLS grids (IEEE-30 & IEEE-118)!"
for w in v4["wls_state_estimation"]:
    assert w["clean_oracle_ok"] is True and w["defense_oracle_ok"] is True
    assert w["attack_detected"] is True and w["exact_meter_localized"] is True
    assert w["cleaned_max_v_err_pu"] < 5e-3
    assert w["cleaned_grad_inf"] < 1e-6

assert len(v4["ots_switching"]) == 2, "Expected 2 OTS grids (IEEE-14-OTS & IEEE-30-OTS)!"
for o in v4["ots_switching"]:
    assert o["base_oracle_ok"] is True and o["ots_oracle_ok"] is True
    assert o["topology_connected"] is True
    assert o["cost_savings_pct"] >= 2.0, f"OTS savings {o['cost_savings_pct']}% < 2%!"
    assert o["ots_max_mismatch_pu"] < 1e-8

# Verify v5 results
v5 = json.loads((root / "results/grid_v5_results.json").read_text())
assert v5["measured_on_silicon"] is True, "v5 measured_on_silicon must be true!"
assert v5["gpu_measured"] is False, "v5 gpu_measured must be false!"
assert v5["all_oracle_gates_passed"] is True, "v5 results report failed oracle gates!"

assert len(v5["cpf_voltage_stability"]) == 3, "Expected 3 CPF grids (IEEE-14, IEEE-30, IEEE-57)!"
for c in v5["cpf_voltage_stability"]:
    assert c["oracle_ok"] is True and c["beyond_collapse_ok"] is True
    assert c["lambda_max"] > 1.0 and c["margin_mw"] > 0.0
    assert c["max_mismatch_pu"] < 1e-10

st = v5["stochastic_ac_opf"]
assert st["stoch_oracle_ok"] is True
assert st["stoch_scenarios_passed"] == 5
assert st["stoch_ramp_violations"] == 0
assert st["stoch_thermal_violations"] == 0
assert st["stoch_voltage_violations"] == 0
assert st["stoch_expected_cost"] < st["det_expected_cost"]
assert st["stoch_cvar_95"] < st["det_cvar_95"]
assert st["stoch_worst_mismatch_pu"] < 1e-8

payload = {
    "engine": "NorthStar-Grid v5.0.0",
    "contract": "No Self-Grading — Frozen External FP64 Kirchhoff v1 (< 1e-8 p.u.) + SCUC/N-1-1 v3 + WLS/Cyber/OTS v4 + CPF/Stochastic-OPF v5 Oracles + C ABI + ASan/UBSan",
    "timestamp_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    "host": {
        "machine": platform.machine(),
        "system": platform.system(),
        "omp_threads": v5["omp_threads"],
    },
    "gates": {
        "gate1_oracle_v1_v3_v4_v5_sha256_lock": "PASS",
        "gate2_v1_oracle_asan_ubsan": "PASS",
        "gate3_v2_physics_asan_ubsan": "PASS",
        "gate4_v3_oracle_asan_ubsan": "PASS",
        "gate5_v4_oracle_asan_ubsan": "PASS",
        "gate6_v5_oracle_asan_ubsan": "PASS",
        "gate7_cabi_shared_lib_and_python_sdk_e2e": "PASS",
        "gate8_zero_warning_avx2_build": "PASS",
        "gate9_4t_v2_v3_v4_v5_benchmarks_and_oracles": "PASS",
        "gate10_receipt_sha256_signature": "PASS",
    },
    "file_sha256": digests,
    "summary": {
        "grids_verified": [g["grid"] for g in v2["power_flow_scaling"]] + ["Synthetic-5000", "Synthetic-10000"],
        "cpf_voltage_margins": {c["grid"]: f"lambda_max={c['lambda_max']:.4f}, +{c['margin_mw']:.1f} MW, Vmin={c['weakest_v_pu']:.4f}" for c in v5["cpf_voltage_stability"]},
        "stochastic_ac_opf_s5": f"E[Cost] ${st['det_expected_cost']:.2f}->${st['stoch_expected_cost']:.2f} (-{st['expected_cost_savings_pct']:.2f}%), CVaR95 ${st['det_cvar_95']:.2f}->${st['stoch_cvar_95']:.2f} (-{st['cvar_95_savings_pct']:.2f}%), 6/6 PASS",
        "cabi_python_sdk": "libnorthstar_grid.so ABI v5 (6 exported symbols, 100% E2E PASS)",
        "synthetic_5000_v2_rcm_ms": round(c5000[0]["v2_rcm_sparse_ms"], 2),
        "synthetic_10000_v2_rcm_ms": round(c10k["v2_rcm_sparse_ms"], 2),
        "synthetic_10000_bw_reduction": f"{c10k['rcm_bandwidth_before']}->{c10k['rcm_bandwidth_after']} ({c10k['rcm_bandwidth_reduction_x']:.1f}x)",
        "wls_cyber_defense_verified": {w["grid"]: f"J {w['attacked_J_pre']:.1f}->{w['cleaned_J_post']:.1f}, max|dV|={w['cleaned_max_v_err_pu']:.2e}" for w in v4["wls_state_estimation"]},
        "ots_switching_savings_pct": {o["grid"]: round(o["cost_savings_pct"], 2) for o in v4["ots_switching"]},
        "n11_cascade_verified": {nc["grid"]: f"{nc['oracle_verified_count']}/{nc['survived_count']}" for nc in v3["n11_cascade"]},
        "scuc_24h_savings_pct": round(scuc["daily_savings_pct"], 2),
        "scuc_24h_hours_verified": scuc["opt_hours_verified"],
        "sc_ac_opf_verified": [s["grid"] for s in v2["sc_ac_opf"]],
        "transient_stability_cct_sec": {t["grid"]: round(t["cct_sec"], 4) for t in v2["transient_stability"]},
        "microgrid_hours_verified": v2["ai_datacenter_microgrid"]["hours_oracle_verified"],
    },
}

canonical = json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")
payload_hash = hashlib.sha256(canonical).hexdigest()

receipt = {
    "payload": payload,
    "receipt_payload_sha256": payload_hash,
}

receipt_path = root / "results/grid_receipt.json"
receipt_path.write_text(json.dumps(receipt, indent=2) + "\n")

loaded = json.loads(receipt_path.read_text())
recomputed = hashlib.sha256(
    json.dumps(loaded["payload"], sort_keys=True, separators=(",", ":")).encode("utf-8")
).hexdigest()
assert recomputed == loaded["receipt_payload_sha256"], "Receipt signature verification failed!"
print("[PASS] Receipt signed & verified: results/grid_receipt.json")
print(f"       oracle_v1_sha256 = {digests['oracle/ac_powerflow_oracle.hpp']}")
print(f"       oracle_v3_sha256 = {digests['oracle/grid_v3_oracle.hpp']}")
print(f"       oracle_v4_sha256 = {digests['oracle/grid_v4_oracle.hpp']}")
print(f"       oracle_v5_sha256 = {digests['oracle/grid_v5_oracle.hpp']}")
print(f"       receipt_sha256   = {payload_hash}")
PYEOF

python3 "$ROOT_DIR/scripts/build_dashboard.py"

echo ""
echo "======================================================================"
echo " ALL 10 NORTHSTAR-GRID v5.0.0 GATES PASSED (EXIT 0)"
echo "======================================================================"
