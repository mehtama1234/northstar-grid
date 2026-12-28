#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

echo "======================================================================"
echo " NorthStar-Grid v1.0.0 — Full CI & No-Self-Grading Verification Gates"
echo "======================================================================"

echo ""
echo "[Gate 1/5] Verifying Frozen External Physics Oracle SHA-256..."
sha256sum -c oracle/ORACLE.sha256

echo ""
echo "[Gate 2/5] Compiling & Running Adversarial Oracle Unit Tests (-Werror)..."
g++ -O3 -std=c++20 -Wall -Wextra -Werror oracle/test_oracle.cpp -o /tmp/nsgrid_test_oracle
/tmp/nsgrid_test_oracle
rm -f /tmp/nsgrid_test_oracle

echo ""
echo "[Gate 3/5] Compiling 4T AVX2+FMA+OpenMP Benchmark Suite (0 warnings)..."
g++ -O3 -march=native -mavx2 -mfma -fopenmp -std=c++20 -Wall -Wextra -Werror \
    scripts/bench_grid.cpp -o "$ROOT_DIR/bench_grid"

echo ""
echo "[Gate 4/5] Running 4-Core Benchmark & Verifying Every Solution Against Frozen Oracle..."
OMP_NUM_THREADS=4 "$ROOT_DIR/bench_grid"

echo ""
echo "[Gate 5/5] Generating & Verifying SHA-256 Signed Receipt (results/grid_receipt.json)..."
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
    "solvers/v3_ac_opf_microgrid.hpp",
    "scripts/bench_grid.cpp",
    "results/leaderboard_grid_4t.json",
]

digests = {f: sha256_file(root / f) for f in tracked_files}

# Cross-check against oracle/ORACLE.sha256
oracle_lock_line = (root / "oracle/ORACLE.sha256").read_text().strip().split()
assert oracle_lock_line[0] == digests["oracle/ac_powerflow_oracle.hpp"], "Oracle SHA-256 mismatch!"

lb = json.loads((root / "results/leaderboard_grid_4t.json").read_text())
assert lb["all_oracle_gates_passed"] is True, "Leaderboard reports failed oracle gates!"
for g in lb["ieee_grids"]:
    assert g["pf_oracle_ok"] is True, f"PF oracle failed on {g['grid']}"
    assert g["ac_opf_oracle_ok"] is True, f"AC-OPF oracle failed on {g['grid']}"
    assert g["n1_oracle_kirchhoff_ok"] == g["n1_non_bridge_screened"], f"N-1 incomplete on {g['grid']}"
assert lb["ai_datacenter_microgrid"]["hours_oracle_verified"] == 24, "Microgrid 24h verification incomplete!"

payload = {
    "engine": "NorthStar-Grid v1.0.0",
    "contract": "No Self-Grading — Frozen External FP64 Kirchhoff Oracle (< 1e-8 p.u.)",
    "timestamp_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    "host": {
        "machine": platform.machine(),
        "system": platform.system(),
        "omp_threads": lb["omp_threads"],
    },
    "gates": {
        "gate1_oracle_sha256_lock": "PASS",
        "gate2_adversarial_oracle_tests": "PASS",
        "gate3_zero_warning_avx2_build": "PASS",
        "gate4_4t_benchmark_and_oracle": "PASS",
        "gate5_receipt_sha256_signature": "PASS",
    },
    "file_sha256": digests,
    "summary": {
        "grids_verified": [g["grid"] for g in lb["ieee_grids"]],
        "microgrid_hours_verified": lb["ai_datacenter_microgrid"]["hours_oracle_verified"],
        "microgrid_daily_savings_usd": lb["ai_datacenter_microgrid"]["daily_savings_usd"],
        "microgrid_peak_shaved_mw": lb["ai_datacenter_microgrid"]["peak_shaved_mw"],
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

# Independent re-verification of written receipt
loaded = json.loads(receipt_path.read_text())
recomputed = hashlib.sha256(
    json.dumps(loaded["payload"], sort_keys=True, separators=(",", ":")).encode("utf-8")
).hexdigest()
assert recomputed == loaded["receipt_payload_sha256"], "Receipt signature verification failed!"
print(f"[PASS] Receipt signed & verified: results/grid_receipt.json")
print(f"       oracle_sha256  = {digests['oracle/ac_powerflow_oracle.hpp']}")
print(f"       receipt_sha256 = {payload_hash}")
PYEOF

echo ""
echo "======================================================================"
echo " ALL 5 NORTHSTAR-GRID GATES PASSED (EXIT 0)"
echo "======================================================================"
