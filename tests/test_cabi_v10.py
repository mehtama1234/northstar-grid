#!/usr/bin/env python3
"""
NorthStar-Grid v10.0.0 — End-to-End C ABI v10 & Python ctypes SDK Verification Test
Exercises all 16 exported symbols in lib/libnorthstar_grid.so (v5..v10)
and verifies every numerical & frozen-oracle invariant (v1, v4..v10).
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v10.0.0 C ABI v10 + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version
    ver = ng.version()
    abi = ng.abi_version()
    assert ver, f"Expected non-empty version string, got {ver!r}"
    assert abi >= 10, f"Expected ABI version >= 10, got {abi}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi}")

    # 2-13. Verify all 12 previous solver symbols (v5..v9) remain 100% functional
    pf30 = ng.solve_ieee30()
    assert pf30.converged and pf30.oracle_ok and pf30.max_mismatch_pu < 1e-11
    pf1000 = ng.solve_rcm_1000()
    assert pf1000.converged and pf1000.oracle_ok and pf1000.max_mismatch_pu < 1e-11
    cpf30 = ng.cpf_margin_ieee30()
    assert cpf30.oracle_ok and cpf30.beyond_collapse_ok and cpf30.max_mismatch_pu < 1e-10
    wls30 = ng.wls_cyber_check_ieee30(25.0)
    assert wls30.oracle_ok and wls30.attack_detected and wls30.exact_localized
    hvdc = ng.hvdc_hybrid_ieee30()
    assert hvdc.converged and hvdc.oracle_ok and hvdc.max_ac_mismatch_pu < 1e-12
    dist = ng.three_phase_rebalance_123()
    assert dist.oracle_ok and dist.vuf_after_pct < 1.0 and dist.max_mismatch_pu < 1e-12
    modal = ng.modal_pss_kundur()
    assert modal.oracle_ok and modal.damping_after_pct >= 15.0 and modal.max_eigen_residual < 1e-12
    dlr = ng.dlr_opf_ieee30()
    assert dlr.oracle_ok and dlr.temp_violations == 0 and dlr.dlr_kirchhoff_mis_pu < 1e-11
    mg = ng.microgrid_bess_100mw()
    assert mg.oracle_ok and mg.cost_savings_pct >= 15.0 and mg.peak_reduction_pct >= 20.0
    gfm = ng.gfm_vsm_stability()
    assert gfm.oracle_ok and gfm.gfl_violates_nadir and gfm.gfm_meets_grid_code
    harm = ng.harmonic_thd_ieee30()
    assert harm.oracle_ok and harm.buses_violating_after == 0 and harm.max_filtered_res_pu < 1e-13
    bs30 = ng.blackstart_restore(30)
    assert bs30.oracle_ok and bs30.steps_passed == 8 and bs30.total_trips == 0
    print("  [PASS] All 12 v5..v9 solver symbols verified backwards-compatible")

    # 14. ns_grid_lmp_opf_ieee30 (v19)
    lmp = ng.lmp_opf_ieee30()
    assert lmp.oracle_ok, f"LMP AC-OPF IEEE-30 failed: {lmp}"
    assert lmp.buses == 30 and lmp.binding_thermal_lines >= 1
    assert lmp.ac_max_mismatch_pu < 1e-11
    assert lmp.max_lmp_oracle_err < 1e-10
    assert lmp.max_kkt_err < 1e-8
    assert lmp.merchandising_surplus_hr >= 0.0
    assert lmp.lmp_spread > 0.5
    print(
        f"  [PASS] ns_grid_lmp_opf_ieee30: Cost=${lmp.total_cost_hr:.2f}/hr, "
        f"LMP=${lmp.min_lmp:.2f}..${lmp.max_lmp:.2f}/MWh (spread ${lmp.lmp_spread:.2f}), "
        f"bind={lmp.binding_thermal_lines}, FTR=${lmp.merchandising_surplus_hr:.2f}/hr, "
        f"KKT={lmp.max_kkt_err:.2e}, {lmp.runtime_ms:.2f} ms, Oracle v10=PASS"
    )

    # 15. ns_grid_short_circuit_ieee30 (v20)
    sc = ng.short_circuit_ieee30()
    assert sc.oracle_ok, f"Short-Circuit IEEE-30 failed: {sc}"
    assert sc.buses == 30 and sc.total_faults == 120 and sc.faults_passed == 120
    assert sc.breaker_violations == 0
    assert sc.max_zbus_inv_err < 1e-12
    assert sc.max_abc_i_err_pu < 1e-11
    assert sc.max_abc_v_err_pu < 1e-11
    assert sc.max_bolted_boundary_err_pu < 1e-11
    assert sc.min_breaker_margin_ka > 0.0
    print(
        f"  [PASS] ns_grid_short_circuit_ieee30: {sc.faults_passed}/{sc.total_faults} faults, "
        f"Max I''k={sc.system_max_fault_ka:.2f} kA (Bus {sc.worst_fault_bus}, {sc.worst_fault_type}), "
        f"Duty={sc.max_breaker_duty_pct:.2f}%, Margin={sc.min_breaker_margin_ka:.2f} kA, "
        f"||YZ-I||={sc.max_zbus_inv_err:.2e}, {sc.runtime_ms:.2f} ms, Oracle v10=PASS"
    )

    print("=== ALL 16 C ABI v10 SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
