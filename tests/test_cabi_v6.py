#!/usr/bin/env python3
"""
NorthStar-Grid v6.0.0 — End-to-End C ABI v6 & Python ctypes SDK Verification Test
Exercises all 8 exported symbols in lib/libnorthstar_grid.so (6 v5 + 2 v6)
and verifies every numerical & frozen-oracle invariant (v1, v4, v5, v6).
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v6.0.0 C ABI v6 + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version (backwards-compatible ABI >= 6)
    ver = ng.version()
    abi = ng.abi_version()
    assert abi >= 6, f"Expected ABI version >= 6, got {abi}"
    assert ver and int(ver.split(".")[0]) >= 6, f"Expected major version >= 6, got {ver!r}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi} (v6 ABI compatible)")

    # 2-5. Verify v5 symbols remain 100% functional
    pf30 = ng.solve_ieee30()
    assert pf30.converged and pf30.oracle_ok and pf30.max_mismatch_pu < 1e-11
    pf1000 = ng.solve_rcm_1000()
    assert pf1000.converged and pf1000.oracle_ok and pf1000.max_mismatch_pu < 1e-11
    cpf30 = ng.cpf_margin_ieee30()
    assert cpf30.oracle_ok and cpf30.beyond_collapse_ok and cpf30.max_mismatch_pu < 1e-10
    wls30 = ng.wls_cyber_check_ieee30(25.0)
    assert wls30.oracle_ok and wls30.attack_detected and wls30.exact_localized
    print("  [PASS] All 4 v5 solver symbols (ieee30, rcm_1000, cpf_margin, wls_cyber) verified")

    # 6. ns_grid_hvdc_hybrid_ieee30
    hvdc = ng.hvdc_hybrid_ieee30()
    assert hvdc.converged and hvdc.oracle_ok, f"HVDC hybrid failed: {hvdc}"
    assert hvdc.ac_buses == 30 and hvdc.dc_buses == 4 and hvdc.converters == 4
    assert hvdc.max_ac_mismatch_pu < 1e-12
    assert hvdc.max_dc_mismatch_pu < 1e-12
    assert hvdc.max_conv_balance_err_pu < 1e-12
    assert 0.95 <= hvdc.min_v_dc_pu <= hvdc.max_v_dc_pu <= 1.05
    assert hvdc.wind_delivered_mw >= 149.9 and hvdc.ai_dc_delivered_mw >= 99.9
    print(
        f"  [PASS] ns_grid_hvdc_hybrid_ieee30: {hvdc.ac_buses}AC+{hvdc.dc_buses}DC/"
        f"{hvdc.converters}VSC, wind={hvdc.wind_delivered_mw:.1f} MW -> AI-DC={hvdc.ai_dc_delivered_mw:.1f} MW, "
        f"ac_mis={hvdc.max_ac_mismatch_pu:.2e}, dc_mis={hvdc.max_dc_mismatch_pu:.2e}, "
        f"conv_bal={hvdc.max_conv_balance_err_pu:.2e}, {hvdc.runtime_ms:.3f} ms, Oracle v6=PASS"
    )

    # 7. ns_grid_3phase_rebalance_123
    dist = ng.three_phase_rebalance_123()
    assert dist.oracle_ok, f"3-phase rebalance 123 failed: {dist}"
    assert dist.num_nodes == 123 and dist.num_lines == 122
    assert dist.vuf_before_pct > 2.5 and dist.vuf_after_pct < 1.0
    assert dist.loss_after_kw < dist.loss_before_kw
    assert 0.95 <= dist.min_v_after_pu <= dist.max_v_after_pu <= 1.05
    assert dist.max_mismatch_pu < 1e-12
    print(
        f"  [PASS] ns_grid_3phase_rebalance_123: {dist.num_nodes}N/{dist.num_lines}L, "
        f"VUF {dist.vuf_before_pct:.3f}%->{dist.vuf_after_pct:.3f}% (-{dist.vuf_reduction_pct:.1f}%), "
        f"Loss {dist.loss_before_kw:.2f}->{dist.loss_after_kw:.2f} kW (-{dist.loss_reduction_pct:.1f}%), "
        f"mis={dist.max_mismatch_pu:.2e}, {dist.runtime_ms:.2f} ms, Oracle v6=PASS"
    )

    print("=== ALL 8 C ABI v6 SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
