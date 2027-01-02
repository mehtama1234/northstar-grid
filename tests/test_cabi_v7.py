#!/usr/bin/env python3
"""
NorthStar-Grid v7.0.0 — End-to-End C ABI v7 & Python ctypes SDK Verification Test
Exercises all 10 exported symbols in lib/libnorthstar_grid.so (6 v5 + 2 v6 + 2 v7)
and verifies every numerical & frozen-oracle invariant (v1, v4, v5, v6, v7).
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v7.0.0 C ABI v7 + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version (backwards-compatible ABI >= 7)
    ver = ng.version()
    abi = ng.abi_version()
    assert abi >= 7, f"Expected ABI version >= 7, got {abi}"
    assert ver and int(ver.split(".")[0]) >= 7, f"Expected major version >= 7, got {ver!r}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi} (v7 ABI compatible)")

    # 2-7. Verify all 6 previous solver symbols (v5 + v6) remain 100% functional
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
    print("  [PASS] All 6 v5+v6 solver symbols verified backwards-compatible")

    # 8. ns_grid_modal_pss_kundur (v13)
    modal = ng.modal_pss_kundur()
    assert modal.oracle_ok, f"Modal PSS Kundur failed: {modal}"
    assert modal.num_machines == 4 and modal.base_states == 16 and modal.pss_states == 24
    assert 0.3 <= modal.interarea_freq_hz <= 1.0
    assert modal.damping_before_pct < 5.0 and modal.damping_after_pct >= 15.0
    assert modal.max_eigen_residual < 1e-12
    assert modal.max_part_sum_err < 1e-12
    print(
        f"  [PASS] ns_grid_modal_pss_kundur: {modal.num_machines}G "
        f"({modal.base_states}->{modal.pss_states} states), f_ia={modal.interarea_freq_hz:.4f} Hz, "
        f"zeta {modal.damping_before_pct:.2f}%->{modal.damping_after_pct:.2f}%, "
        f"eig_res={modal.max_eigen_residual:.2e}, part_err={modal.max_part_sum_err:.2e}, "
        f"{modal.runtime_ms:.2f} ms, Oracle v7=PASS"
    )

    # 9. ns_grid_dlr_opf_ieee30 (v14)
    dlr = ng.dlr_opf_ieee30()
    assert dlr.oracle_ok, f"DLR OPF IEEE-30 failed: {dlr}"
    assert dlr.buses == 30 and dlr.branches == 41 and dlr.temp_violations == 0
    assert dlr.dlr_cost_per_hr < dlr.static_cost_per_hr
    assert dlr.max_conductor_temp_c <= 75.0 + 1e-6
    assert dlr.max_heat_err_w_m < 1e-12
    assert dlr.dlr_kirchhoff_mis_pu < 1e-11
    print(
        f"  [PASS] ns_grid_dlr_opf_ieee30: {dlr.buses}B/{dlr.branches}E, "
        f"${dlr.static_cost_per_hr:.2f}->${dlr.dlr_cost_per_hr:.2f}/hr (-{dlr.cost_savings_pct:.2f}%), "
        f"ampacity +{dlr.avg_ampacity_gain_pct:.1f}%, max_Tc={dlr.max_conductor_temp_c:.2f} C, "
        f"heat_err={dlr.max_heat_err_w_m:.2e} W/m, AC_mis={dlr.dlr_kirchhoff_mis_pu:.2e}, "
        f"{dlr.runtime_ms:.2f} ms, Oracle v7=PASS"
    )

    print("=== ALL 10 C ABI v7 SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
