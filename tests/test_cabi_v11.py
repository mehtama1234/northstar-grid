#!/usr/bin/env python3
"""
NorthStar-Grid v11.0.0 — End-to-End C ABI v11 & Python ctypes SDK Verification Test
Exercises all 18 exported symbols in lib/libnorthstar_grid.so (v5..v11)
and verifies every numerical & frozen-oracle invariant (v1, v4..v11).
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v11.0.0 C ABI v11 + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version
    ver = ng.version()
    abi = ng.abi_version()
    assert ver == "11.0.0", f"Expected version 11.0.0, got {ver!r}"
    assert abi == 11, f"Expected ABI version 11, got {abi}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi}")

    # 2-15. Verify all 14 previous solver symbols (v5..v10) remain 100% functional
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
    lmp = ng.lmp_opf_ieee30()
    assert lmp.oracle_ok and lmp.binding_thermal_lines >= 1 and lmp.ac_max_mismatch_pu < 1e-11
    sc = ng.short_circuit_ieee30()
    assert sc.oracle_ok and sc.faults_passed == 120 and sc.breaker_violations == 0
    print("  [PASS] All 14 v5..v10 solver symbols verified backwards-compatible")

    # 16. ns_grid_voltage_collapse_cpf_ieee30 (v21)
    vc = ng.voltage_collapse_cpf_ieee30()
    assert vc.oracle_ok, f"Voltage-collapse CPF+VAR IEEE-30 failed: {vc}"
    assert vc.buses == 30 and vc.var_buses_used >= 1
    assert vc.margin_uplift_pct >= 15.0
    assert vc.comp_lambda_max > vc.base_lambda_max > 1.0
    assert vc.max_kirchhoff_mismatch_pu < 1e-11
    assert vc.sigma_min_nose < 0.35 * vc.sigma_min_base
    print(
        f"  [PASS] ns_grid_voltage_collapse_cpf_ieee30: lam {vc.base_lambda_max:.4f}->{vc.comp_lambda_max:.4f}, "
        f"Margin {vc.base_margin_mw:.2f}->{vc.comp_margin_mw:.2f} MW (+{vc.margin_uplift_pct:.2f}% with {vc.total_var_mvar:.1f} MVAr), "
        f"sig_min {vc.sigma_min_base:.2e}->{vc.sigma_min_nose:.2e}, AC_mis={vc.max_kirchhoff_mismatch_pu:.2e}, "
        f"{vc.runtime_ms:.2f} ms, Oracle v11=PASS"
    )

    # 17. ns_grid_multiarea_agc_bench (v22)
    agc = ng.multiarea_agc_bench()
    assert agc.oracle_ok, f"Multi-Area AGC benchmark failed: {agc}"
    assert agc.num_areas == 3 and agc.nerc_bal001_ok
    assert agc.droop_ss_freq_err_hz >= 0.05
    assert agc.agc_nadir_hz > 59.5
    assert agc.agc_ss_freq_err_hz < 1e-3
    assert agc.agc_ss_ace_pu < 1e-3
    assert agc.max_traj_err < 1e-9
    print(
        f"  [PASS] ns_grid_multiarea_agc_bench: 3-Area 100 MW | Droop ss|df|={agc.droop_ss_freq_err_hz:.4f} Hz | "
        f"AGC nadir={agc.agc_nadir_hz:.4f} Hz (BAL-001 OK), ss|df|={agc.agc_ss_freq_err_hz:.2e} Hz, "
        f"ss|ACE|={agc.agc_ss_ace_pu:.2e}, rk4_err={agc.max_traj_err:.2e}, {agc.runtime_ms:.2f} ms, Oracle v11=PASS"
    )

    print("=== ALL 18 C ABI v11 SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
