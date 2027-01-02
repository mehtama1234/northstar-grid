#!/usr/bin/env python3
"""
NorthStar-Grid v9.0.0 — End-to-End C ABI v9 & Python ctypes SDK Verification Test
Exercises all 14 exported symbols in lib/libnorthstar_grid.so (6 v5 + 2 v6 + 2 v7 + 2 v8 + 2 v9)
and verifies every numerical & frozen-oracle invariant (v1, v4, v5, v6, v7, v8, v9).
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v9.0.0 C ABI v9 + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version (backwards-compatible ABI >= 9)
    ver = ng.version()
    abi = ng.abi_version()
    assert abi >= 9, f"Expected ABI version >= 9, got {abi}"
    assert ver and int(ver.split(".")[0]) >= 9, f"Expected major version >= 9, got {ver!r}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi} (v9 ABI compatible)")

    # 2-11. Verify all 10 previous solver symbols (v5 + v6 + v7 + v8) remain 100% functional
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
    print("  [PASS] All 10 v5+v6+v7+v8 solver symbols verified backwards-compatible")

    # 12. ns_grid_harmonic_thd_ieee30 (v17)
    harm = ng.harmonic_thd_ieee30()
    assert harm.oracle_ok, f"Harmonic THD IEEE-30 failed: {harm}"
    assert harm.buses == 30 and harm.num_harmonics == 4
    assert harm.max_thd_before_pct > 7.0
    assert harm.max_thd_after_pct < 2.5
    assert harm.buses_violating_after == 0
    assert harm.max_unfiltered_res_pu < 1e-13
    assert harm.max_filtered_res_pu < 1e-13
    assert harm.fundamental_pf_mis_pu < 1e-11
    print(
        f"  [PASS] ns_grid_harmonic_thd_ieee30: {harm.max_thd_before_pct:.3f}%->"
        f"{harm.max_thd_after_pct:.3f}% (-{harm.thd_reduction_pct:.1f}%), "
        f"viol {harm.buses_violating_before}->{harm.buses_violating_after}, "
        f"Q_flt={harm.total_filter_mvar:.1f} MVAr, res={harm.max_filtered_res_pu:.2e}, "
        f"{harm.runtime_ms:.2f} ms, Oracle v9=PASS"
    )

    # 13. ns_grid_blackstart_restore (v18: IEEE-14 & IEEE-30)
    bs14 = ng.blackstart_restore(14)
    assert bs14.oracle_ok, f"Black-start IEEE-14 failed: {bs14}"
    assert bs14.buses == 14 and bs14.num_steps == 6 and bs14.steps_passed == 6
    assert bs14.total_trips == 0 and bs14.worst_mismatch_pu < 1e-12
    assert 0.90 <= bs14.min_v_pu <= bs14.max_v_pu <= 1.10
    assert bs14.max_line_loading_pct <= 100.0
    assert bs14.final_critical_pct >= 100.0 - 1e-6 and bs14.final_total_pct >= 100.0 - 1e-6
    print(
        f"  [PASS] ns_grid_blackstart_restore(14): {bs14.steps_passed}/{bs14.num_steps} steps, "
        f"{bs14.total_load_mw:.1f} MW (crit 100%), V=[{bs14.min_v_pu:.4f},{bs14.max_v_pu:.4f}], "
        f"max_line={bs14.max_line_loading_pct:.1f}%, mis={bs14.worst_mismatch_pu:.2e}, "
        f"{bs14.runtime_ms:.2f} ms, Oracle v9=PASS"
    )

    bs30 = ng.blackstart_restore(30)
    assert bs30.oracle_ok, f"Black-start IEEE-30 failed: {bs30}"
    assert bs30.buses == 30 and bs30.num_steps == 8 and bs30.steps_passed == 8
    assert bs30.total_trips == 0 and bs30.worst_mismatch_pu < 1e-12
    assert 0.90 <= bs30.min_v_pu <= bs30.max_v_pu <= 1.10
    assert bs30.max_line_loading_pct <= 100.0
    assert bs30.final_critical_pct >= 100.0 - 1e-6 and bs30.final_total_pct >= 100.0 - 1e-6
    print(
        f"  [PASS] ns_grid_blackstart_restore(30): {bs30.steps_passed}/{bs30.num_steps} steps, "
        f"{bs30.total_load_mw:.1f} MW (crit 100%), V=[{bs30.min_v_pu:.4f},{bs30.max_v_pu:.4f}], "
        f"max_line={bs30.max_line_loading_pct:.1f}%, mis={bs30.worst_mismatch_pu:.2e}, "
        f"{bs30.runtime_ms:.2f} ms, Oracle v9=PASS"
    )

    print("=== ALL 14 C ABI v9 SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
