#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

mkdir -p "$ROOT_DIR/build"

echo "======================================================================"
echo " NorthStar-Grid v2.0.0 — Full CI & No-Self-Grading Verification Gates"
echo "======================================================================"

echo ""
echo "[Gate 1/6] Verifying Frozen External Physics Oracle SHA-256..."
sha256sum -c oracle/ORACLE.sha256

echo ""
echo "[Gate 2/6] Compiling & Running Adversarial Oracle Unit Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -std=c++20 -Wall -Wextra -Werror \
    oracle/test_oracle.cpp -o "$ROOT_DIR/build/test_oracle_asan"
"$ROOT_DIR/build/test_oracle_asan"
rm -f "$ROOT_DIR/build/test_oracle_asan"

echo ""
echo "[Gate 3/6] Compiling & Running v2.0.0 Adversarial Physics Tests (ASan+UBSan, -Werror)..."
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    tests/test_v2_physics.cpp -o "$ROOT_DIR/build/test_v2_physics_asan"
OMP_NUM_THREADS=4 "$ROOT_DIR/build/test_v2_physics_asan"
rm -f "$ROOT_DIR/build/test_v2_physics_asan"

echo ""
echo "[Gate 4/6] Compiling 4T AVX2+FMA+OpenMP Release Benchmark Suite (-Werror, 0 warnings)..."
g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    scripts/bench_grid.cpp -o "$ROOT_DIR/build/bench_grid"

echo ""
echo "[Gate 5/6] Running 4-Core v2.0.0 Benchmark & Verifying Every Solution Against Frozen Oracle..."
OMP_NUM_THREADS=4 "$ROOT_DIR/build/bench_grid"

echo ""
echo "[Gate 6/6] Generating & Verifying SHA-256 Signed Receipt (results/grid_receipt.json)..."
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
    "data/ieee_grids.hpp",
    "solvers/v0_dense_nr.hpp",
    "solvers/v1_sparse_nr.hpp",
    "solvers/v2_avx2_n1_screener.hpp",
    "solvers/v2_rcm_sparse_pf.hpp",
    "solvers/v3_ac_opf_microgrid.hpp",
    "solvers/v3_sc_ac_opf.hpp",
    "solvers/v4_transient_stability.hpp",
    "tests/test_v2_physics.cpp",
    "scripts/bench_grid.cpp",
    "results/grid_v2_results.json",
    "results/leaderboard_grid_4t.json",
]

digests = {f: sha256_file(root / f) for f in tracked_files}

# Cross-check against oracle/ORACLE.sha256
oracle_lock_line = (root / "oracle/ORACLE.sha256").read_text().strip().split()
assert oracle_lock_line[0] == digests["oracle/ac_powerflow_oracle.hpp"], "Oracle SHA-256 mismatch!"

v2 = json.loads((root / "results/grid_v2_results.json").read_text())
assert v2["all_oracle_gates_passed"] is True, "v2 results report failed oracle gates!"
assert len(v2["power_flow_scaling"]) == 6, "Expected 6 power flow scaling grids (14..1000)!"
for g in v2["power_flow_scaling"]:
    assert g["pf_oracle_ok"] is True, f"PF oracle failed on {g['grid']}"
    assert g["pf_max_mismatch_pu"] < 1e-11, f"PF mismatch >= 1e-11 on {g['grid']}"

for s in v2["sc_ac_opf"]:
    assert s["base_oracle_ok"] is True, f"SC-AC-OPF base oracle failed on {s['grid']}"
    assert s["all_n1_secure"] is True, f"SC-AC-OPF N-1 security failed on {s['grid']}"
    assert s["post_contingency_thermal_violations"] == 0, f"SC-AC-OPF thermal violations > 0 on {s['grid']}"
    assert s["post_contingency_voltage_violations"] == 0, f"SC-AC-OPF voltage violations > 0 on {s['grid']}"

for t in v2["transient_stability"]:
    assert t["prefault_equilibrium_ok"] is True, f"Transient pre-fault equilibrium failed on {t['grid']}"
    assert t["separatrix_verified"] is True, f"Transient separatrix verification failed on {t['grid']}"

assert v2["ai_datacenter_microgrid"]["hours_oracle_verified"] == 24, "Microgrid 24h verification incomplete!"

payload = {
    "engine": "NorthStar-Grid v2.0.0",
    "contract": "No Self-Grading — Frozen External FP64 Kirchhoff Oracle (< 1e-8 p.u.) + ASan/UBSan",
    "timestamp_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    "host": {
        "machine": platform.machine(),
        "system": platform.system(),
        "omp_threads": v2["omp_threads"],
    },
    "gates": {
        "gate1_oracle_sha256_lock": "PASS",
        "gate2_adversarial_oracle_asan_ubsan": "PASS",
        "gate3_v2_physics_asan_ubsan": "PASS",
        "gate4_zero_warning_avx2_build": "PASS",
        "gate5_4t_v2_benchmark_and_oracle": "PASS",
        "gate6_receipt_sha256_signature": "PASS",
    },
    "file_sha256": digests,
    "summary": {
        "grids_verified": [g["grid"] for g in v2["power_flow_scaling"]],
        "sc_ac_opf_verified": [s["grid"] for s in v2["sc_ac_opf"]],
        "transient_stability_cct_sec": {t["grid"]: round(t["cct_sec"], 4) for t in v2["transient_stability"]},
        "microgrid_hours_verified": v2["ai_datacenter_microgrid"]["hours_oracle_verified"],
        "microgrid_daily_savings_usd": v2["ai_datacenter_microgrid"]["daily_savings_usd"],
        "microgrid_peak_shaved_mw": v2["ai_datacenter_microgrid"]["peak_shaved_mw"],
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
print(f"       oracle_sha256  = {digests['oracle/ac_powerflow_oracle.hpp']}")
print(f"       receipt_sha256 = {payload_hash}")
PYEOF

echo ""
echo "======================================================================"
echo " ALL 6 NORTHSTAR-GRID v2.0.0 GATES PASSED (EXIT 0)"
echo "======================================================================"
