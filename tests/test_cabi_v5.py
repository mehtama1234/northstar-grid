#!/usr/bin/env python3
"""
NorthStar-Grid v5.0.0 — End-to-End C ABI & Python ctypes SDK Verification Test
Exercises all 6 exported symbols in lib/libnorthstar_grid.so and verifies
every numerical & frozen-oracle invariant.
"""

import pathlib
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from northstar_grid import NorthStarGrid  # noqa: E402


def main() -> int:
    print("=== NorthStar-Grid v5.0.0 C ABI + Python ctypes SDK E2E Test ===")
    ng = NorthStarGrid()

    # 1. ns_grid_version & ns_grid_abi_version (backwards-compatible ABI >= 5)
    ver = ng.version()
    abi = ng.abi_version()
    assert abi >= 5, f"Expected ABI version >= 5, got {abi}"
    assert ver and int(ver.split(".")[0]) >= 5, f"Expected major version >= 5, got {ver!r}"
    print(f"  [PASS] ns_grid_version() = {ver!r}, ns_grid_abi_version() = {abi} (v5 ABI compatible)")

    # 2. ns_grid_solve_ieee30
    pf30 = ng.solve_ieee30()
    assert pf30.converged and pf30.oracle_ok, f"IEEE-30 PF failed: {pf30}"
    assert pf30.buses == 30 and pf30.branches == 41
    assert pf30.max_mismatch_pu < 1e-11, f"IEEE-30 mismatch too large: {pf30.max_mismatch_pu}"
    print(
        f"  [PASS] ns_grid_solve_ieee30: {pf30.buses}B/{pf30.branches}E, "
        f"mis={pf30.max_mismatch_pu:.2e} p.u., {pf30.solve_ms:.3f} ms, Oracle v1=PASS"
    )

    # 3. ns_grid_solve_rcm_1000
    pf1000 = ng.solve_rcm_1000()
    assert pf1000.converged and pf1000.oracle_ok, f"Synthetic-1000 PF failed: {pf1000}"
    assert pf1000.buses == 1000
    assert pf1000.bw_after < pf1000.bw_before
    assert pf1000.max_mismatch_pu < 1e-11, f"1000-bus mismatch too large: {pf1000.max_mismatch_pu}"
    print(
        f"  [PASS] ns_grid_solve_rcm_1000: {pf1000.buses}B, BW {pf1000.bw_before}->{pf1000.bw_after}, "
        f"mis={pf1000.max_mismatch_pu:.2e} p.u., {pf1000.solve_ms:.2f} ms, Oracle v1=PASS"
    )

    # 4. ns_grid_cpf_margin_ieee30
    cpf30 = ng.cpf_margin_ieee30()
    assert cpf30.oracle_ok and cpf30.beyond_collapse_ok, f"IEEE-30 CPF failed: {cpf30}"
    assert cpf30.lambda_max > 1.0 and cpf30.margin_mw > 0.0
    assert cpf30.max_mismatch_pu < 1e-10
    print(
        f"  [PASS] ns_grid_cpf_margin_ieee30: lambda_max={cpf30.lambda_max:.4f}, "
        f"margin={cpf30.margin_mw:.2f} MW, weakest_bus={cpf30.weakest_bus} "
        f"(V={cpf30.weakest_v_pu:.4f} p.u.), pts={cpf30.num_points}, "
        f"mis={cpf30.max_mismatch_pu:.2e} p.u., Oracle v5=PASS"
    )

    # 5. ns_grid_wls_cyber_check_ieee30
    wls30 = ng.wls_cyber_check_ieee30(25.0)
    assert wls30.oracle_ok and wls30.attack_detected and wls30.exact_localized, f"WLS failed: {wls30}"
    assert wls30.j_pre > wls30.chi2_thr_pre
    assert wls30.j_post <= wls30.chi2_thr_post
    assert wls30.max_v_err_pu < 5e-3
    assert wls30.grad_inf_post < 1e-6
    print(
        f"  [PASS] ns_grid_wls_cyber_check_ieee30: J {wls30.j_pre:.1f}->{wls30.j_post:.1f}, "
        f"spoofed_idx={wls30.spoofed_idx}, max|dV|={wls30.max_v_err_pu:.2e}, Oracle v4=PASS"
    )

    print("=== ALL 6 C ABI SYMBOLS & PYTHON SDK E2E CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
