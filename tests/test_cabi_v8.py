#!/usr/bin/env python3
"""
NorthStar-Grid v8.0.0 — End-to-End C ABI v8 & Python ctypes SDK Verification Test
Exercises all 12 exported symbols in lib/libnorthstar_grid.so (6 v5 + 2 v6 + 2 v7 + 2 v8)
and verifies every numerical & frozen-oracle invariant (v1, v4, v5, v6, v7, v8).
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v8.0.0 C ABI v8 + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version (backwards-compatible ABI >= 8)
    ver = ng.version()
    abi = ng.abi_version()
    assert abi >= 8, f"Expected ABI version >= 8, got {abi}"
    assert ver and int(ver.split(".")[0]) >= 8, f"Expected major version >= 8, got {ver!r}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi} (v8 ABI compatible)")

    # 2-9. Verify all 8 previous solver symbols (v5 + v6 + v7) remain 100% functional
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
    print("  [PASS] All 8 v5+v6+v7 solver symbols verified backwards-compatible")

    # 10. ns_grid_microgrid_bess_100mw (v15)
    mg = ng.microgrid_bess_100mw()
    assert mg.oracle_ok, f"Microgrid BESS 100MW failed: {mg}"
    assert mg.horizon_hours == 24
    assert mg.cost_savings_pct >= 15.0
    assert mg.peak_reduction_pct >= 20.0
    assert mg.max_power_balance_err_mw < 1e-11
    assert mg.max_soc_err_mwh < 1e-11
    assert mg.end_soc_mwh >= 100.0 - 1e-11
    print(
        f"  [PASS] ns_grid_microgrid_bess_100mw: {mg.horizon_hours}h, "
        f"${mg.naive_total_cost_usd:.2f}->${mg.opt_total_cost_usd:.2f} (-{mg.cost_savings_pct:.2f}%), "
        f"peak {mg.naive_peak_grid_mw:.2f}->{mg.opt_peak_grid_mw:.2f} MW (-{mg.peak_reduction_pct:.2f}%), "
        f"pb_err={mg.max_power_balance_err_mw:.2e} MW, soc_err={mg.max_soc_err_mwh:.2e} MWh, "
        f"{mg.runtime_ms:.2f} ms, Oracle v8=PASS"
    )

    # 11. ns_grid_gfm_vsm_stability (v16)
    gfm = ng.gfm_vsm_stability()
    assert gfm.oracle_ok, f"GFM-VSM stability failed: {gfm}"
    assert gfm.gfl_violates_nadir and gfm.gfm_meets_grid_code
    assert gfm.num_samples == 1001
    assert gfm.gfl_nadir_hz < 59.20
    assert gfm.gfm_nadir_hz >= 59.55
    assert gfm.gfm_max_rocof_hz_s <= 1.0
    assert gfm.max_traj_err_hz < 1e-9
    print(
        f"  [PASS] ns_grid_gfm_vsm_stability: GFL nadir={gfm.gfl_nadir_hz:.4f} Hz "
        f"(RoCoF {gfm.gfl_max_rocof_hz_s:.3f} Hz/s, COLLAPSE) vs "
        f"GFM-VSM nadir={gfm.gfm_nadir_hz:.4f} Hz (RoCoF {gfm.gfm_max_rocof_hz_s:.3f} Hz/s, PASS), "
        f"traj_err={gfm.max_traj_err_hz:.2e} Hz, {gfm.runtime_ms:.2f} ms, Oracle v8=PASS"
    )

    print("=== ALL 12 C ABI v8 SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
