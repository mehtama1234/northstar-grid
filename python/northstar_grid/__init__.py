"""
NorthStar-Grid v6.0.0 — Zero-Dependency Python ctypes SDK
Wraps lib/libnorthstar_grid.so with exact C ABI v6 struct bindings
(100% backwards-compatible with all v5 symbols).
"""

from __future__ import annotations

import ctypes
import os
import pathlib
from dataclasses import dataclass
from typing import Optional


class _NSPFResult(ctypes.Structure):
    _fields_ = [
        ("converged", ctypes.c_int32),
        ("oracle_ok", ctypes.c_int32),
        ("iterations", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("branches", ctypes.c_int32),
        ("bw_before", ctypes.c_int32),
        ("bw_after", ctypes.c_int32),
        ("lu_nnz", ctypes.c_int32),
        ("max_mismatch_pu", ctypes.c_double),
        ("min_v_pu", ctypes.c_double),
        ("max_v_pu", ctypes.c_double),
        ("total_load_mw", ctypes.c_double),
        ("total_loss_mw", ctypes.c_double),
        ("solve_ms", ctypes.c_double),
    ]


class _NSCPFResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("num_points", ctypes.c_int32),
        ("weakest_bus", ctypes.c_int32),
        ("beyond_collapse_ok", ctypes.c_int32),
        ("lambda_max", ctypes.c_double),
        ("base_load_mw", ctypes.c_double),
        ("max_load_mw", ctypes.c_double),
        ("margin_mw", ctypes.c_double),
        ("weakest_v_pu", ctypes.c_double),
        ("max_mismatch_pu", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSWLSResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("attack_detected", ctypes.c_int32),
        ("exact_localized", ctypes.c_int32),
        ("spoofed_idx", ctypes.c_int32),
        ("total_measurements", ctypes.c_int32),
        ("pmu_count", ctypes.c_int32),
        ("j_pre", ctypes.c_double),
        ("j_post", ctypes.c_double),
        ("chi2_thr_pre", ctypes.c_double),
        ("chi2_thr_post", ctypes.c_double),
        ("max_v_err_pu", ctypes.c_double),
        ("grad_inf_post", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSHVDCResult(ctypes.Structure):
    _fields_ = [
        ("converged", ctypes.c_int32),
        ("oracle_ok", ctypes.c_int32),
        ("iterations", ctypes.c_int32),
        ("ac_buses", ctypes.c_int32),
        ("dc_buses", ctypes.c_int32),
        ("converters", ctypes.c_int32),
        ("max_ac_mismatch_pu", ctypes.c_double),
        ("max_dc_mismatch_pu", ctypes.c_double),
        ("max_conv_balance_err_pu", ctypes.c_double),
        ("min_v_dc_pu", ctypes.c_double),
        ("max_v_dc_pu", ctypes.c_double),
        ("max_conv_loading_pct", ctypes.c_double),
        ("total_dc_loss_mw", ctypes.c_double),
        ("total_conv_loss_mw", ctypes.c_double),
        ("wind_delivered_mw", ctypes.c_double),
        ("ai_dc_delivered_mw", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NS3PhaseResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("num_nodes", ctypes.c_int32),
        ("num_lines", ctypes.c_int32),
        ("nodes_rephased", ctypes.c_int32),
        ("vuf_before_pct", ctypes.c_double),
        ("vuf_after_pct", ctypes.c_double),
        ("vuf_reduction_pct", ctypes.c_double),
        ("loss_before_kw", ctypes.c_double),
        ("loss_after_kw", ctypes.c_double),
        ("loss_reduction_pct", ctypes.c_double),
        ("min_v_after_pu", ctypes.c_double),
        ("max_v_after_pu", ctypes.c_double),
        ("max_mismatch_pu", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


@dataclass(frozen=True)
class PowerFlowResult:
    converged: bool
    oracle_ok: bool
    iterations: int
    buses: int
    branches: int
    bw_before: int
    bw_after: int
    lu_nnz: int
    max_mismatch_pu: float
    min_v_pu: float
    max_v_pu: float
    total_load_mw: float
    total_loss_mw: float
    solve_ms: float


@dataclass(frozen=True)
class CPFResult:
    oracle_ok: bool
    num_points: int
    weakest_bus: int
    beyond_collapse_ok: bool
    lambda_max: float
    base_load_mw: float
    max_load_mw: float
    margin_mw: float
    weakest_v_pu: float
    max_mismatch_pu: float
    runtime_ms: float


@dataclass(frozen=True)
class WLSCyberResult:
    oracle_ok: bool
    attack_detected: bool
    exact_localized: bool
    spoofed_idx: int
    total_measurements: int
    pmu_count: int
    j_pre: float
    j_post: float
    chi2_thr_pre: float
    chi2_thr_post: float
    max_v_err_pu: float
    grad_inf_post: float
    runtime_ms: float


@dataclass(frozen=True)
class HVDCHybridResult:
    converged: bool
    oracle_ok: bool
    iterations: int
    ac_buses: int
    dc_buses: int
    converters: int
    max_ac_mismatch_pu: float
    max_dc_mismatch_pu: float
    max_conv_balance_err_pu: float
    min_v_dc_pu: float
    max_v_dc_pu: float
    max_conv_loading_pct: float
    total_dc_loss_mw: float
    total_conv_loss_mw: float
    wind_delivered_mw: float
    ai_dc_delivered_mw: float
    runtime_ms: float


@dataclass(frozen=True)
class ThreePhaseRebalanceResult:
    oracle_ok: bool
    num_nodes: int
    num_lines: int
    nodes_rephased: int
    vuf_before_pct: float
    vuf_after_pct: float
    vuf_reduction_pct: float
    loss_before_kw: float
    loss_after_kw: float
    loss_reduction_pct: float
    min_v_after_pu: float
    max_v_after_pu: float
    max_mismatch_pu: float
    runtime_ms: float


def _find_library(lib_path: Optional[str] = None) -> pathlib.Path:
    if lib_path:
        p = pathlib.Path(lib_path)
        if p.exists():
            return p
        raise FileNotFoundError(f"NorthStar-Grid shared library not found: {p}")

    env_path = os.environ.get("NORTHSTAR_GRID_LIB")
    if env_path:
        p = pathlib.Path(env_path)
        if p.exists():
            return p

    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    candidate = repo_root / "lib" / "libnorthstar_grid.so"
    if candidate.exists():
        return candidate
    raise FileNotFoundError(
        f"Cannot locate libnorthstar_grid.so at {candidate}. "
        "Build it first via scripts/run_all_gates.sh or set NORTHSTAR_GRID_LIB."
    )


class NorthStarGrid:
    """Zero-dependency ctypes binding to libnorthstar_grid.so (ABI v6)."""

    def __init__(self, lib_path: Optional[str] = None) -> None:
        self.lib_path = _find_library(lib_path)
        self._lib = ctypes.CDLL(str(self.lib_path))

        self._lib.ns_grid_version.argtypes = []
        self._lib.ns_grid_version.restype = ctypes.c_char_p

        self._lib.ns_grid_abi_version.argtypes = []
        self._lib.ns_grid_abi_version.restype = ctypes.c_int32

        self._lib.ns_grid_solve_ieee30.argtypes = [ctypes.POINTER(_NSPFResult)]
        self._lib.ns_grid_solve_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_solve_rcm_1000.argtypes = [ctypes.POINTER(_NSPFResult)]
        self._lib.ns_grid_solve_rcm_1000.restype = ctypes.c_int32

        self._lib.ns_grid_cpf_margin_ieee30.argtypes = [ctypes.POINTER(_NSCPFResult)]
        self._lib.ns_grid_cpf_margin_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_wls_cyber_check_ieee30.argtypes = [
            ctypes.c_double,
            ctypes.POINTER(_NSWLSResult),
        ]
        self._lib.ns_grid_wls_cyber_check_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_hvdc_hybrid_ieee30.argtypes = [ctypes.POINTER(_NSHVDCResult)]
        self._lib.ns_grid_hvdc_hybrid_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_3phase_rebalance_123.argtypes = [ctypes.POINTER(_NS3PhaseResult)]
        self._lib.ns_grid_3phase_rebalance_123.restype = ctypes.c_int32

    def version(self) -> str:
        raw = self._lib.ns_grid_version()
        return raw.decode("utf-8") if raw else ""

    def abi_version(self) -> int:
        return int(self._lib.ns_grid_abi_version())

    @staticmethod
    def _to_pf(r: _NSPFResult) -> PowerFlowResult:
        return PowerFlowResult(
            converged=bool(r.converged),
            oracle_ok=bool(r.oracle_ok),
            iterations=int(r.iterations),
            buses=int(r.buses),
            branches=int(r.branches),
            bw_before=int(r.bw_before),
            bw_after=int(r.bw_after),
            lu_nnz=int(r.lu_nnz),
            max_mismatch_pu=float(r.max_mismatch_pu),
            min_v_pu=float(r.min_v_pu),
            max_v_pu=float(r.max_v_pu),
            total_load_mw=float(r.total_load_mw),
            total_loss_mw=float(r.total_loss_mw),
            solve_ms=float(r.solve_ms),
        )

    def solve_ieee30(self) -> PowerFlowResult:
        out = _NSPFResult()
        rc = self._lib.ns_grid_solve_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_solve_ieee30 failed with code {rc}")
        return self._to_pf(out)

    def solve_rcm_1000(self) -> PowerFlowResult:
        out = _NSPFResult()
        rc = self._lib.ns_grid_solve_rcm_1000(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_solve_rcm_1000 failed with code {rc}")
        return self._to_pf(out)

    def cpf_margin_ieee30(self) -> CPFResult:
        out = _NSCPFResult()
        rc = self._lib.ns_grid_cpf_margin_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_cpf_margin_ieee30 failed with code {rc}")
        return CPFResult(
            oracle_ok=bool(out.oracle_ok),
            num_points=int(out.num_points),
            weakest_bus=int(out.weakest_bus),
            beyond_collapse_ok=bool(out.beyond_collapse_ok),
            lambda_max=float(out.lambda_max),
            base_load_mw=float(out.base_load_mw),
            max_load_mw=float(out.max_load_mw),
            margin_mw=float(out.margin_mw),
            weakest_v_pu=float(out.weakest_v_pu),
            max_mismatch_pu=float(out.max_mismatch_pu),
            runtime_ms=float(out.runtime_ms),
        )

    def wls_cyber_check_ieee30(self, attack_sigma: float = 25.0) -> WLSCyberResult:
        out = _NSWLSResult()
        rc = self._lib.ns_grid_wls_cyber_check_ieee30(
            ctypes.c_double(attack_sigma), ctypes.byref(out)
        )
        if rc != 0:
            raise RuntimeError(f"ns_grid_wls_cyber_check_ieee30 failed with code {rc}")
        return WLSCyberResult(
            oracle_ok=bool(out.oracle_ok),
            attack_detected=bool(out.attack_detected),
            exact_localized=bool(out.exact_localized),
            spoofed_idx=int(out.spoofed_idx),
            total_measurements=int(out.total_measurements),
            pmu_count=int(out.pmu_count),
            j_pre=float(out.j_pre),
            j_post=float(out.j_post),
            chi2_thr_pre=float(out.chi2_thr_pre),
            chi2_thr_post=float(out.chi2_thr_post),
            max_v_err_pu=float(out.max_v_err_pu),
            grad_inf_post=float(out.grad_inf_post),
            runtime_ms=float(out.runtime_ms),
        )

    def hvdc_hybrid_ieee30(self) -> HVDCHybridResult:
        out = _NSHVDCResult()
        rc = self._lib.ns_grid_hvdc_hybrid_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_hvdc_hybrid_ieee30 failed with code {rc}")
        return HVDCHybridResult(
            converged=bool(out.converged),
            oracle_ok=bool(out.oracle_ok),
            iterations=int(out.iterations),
            ac_buses=int(out.ac_buses),
            dc_buses=int(out.dc_buses),
            converters=int(out.converters),
            max_ac_mismatch_pu=float(out.max_ac_mismatch_pu),
            max_dc_mismatch_pu=float(out.max_dc_mismatch_pu),
            max_conv_balance_err_pu=float(out.max_conv_balance_err_pu),
            min_v_dc_pu=float(out.min_v_dc_pu),
            max_v_dc_pu=float(out.max_v_dc_pu),
            max_conv_loading_pct=float(out.max_conv_loading_pct),
            total_dc_loss_mw=float(out.total_dc_loss_mw),
            total_conv_loss_mw=float(out.total_conv_loss_mw),
            wind_delivered_mw=float(out.wind_delivered_mw),
            ai_dc_delivered_mw=float(out.ai_dc_delivered_mw),
            runtime_ms=float(out.runtime_ms),
        )

    def three_phase_rebalance_123(self) -> ThreePhaseRebalanceResult:
        out = _NS3PhaseResult()
        rc = self._lib.ns_grid_3phase_rebalance_123(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_3phase_rebalance_123 failed with code {rc}")
        return ThreePhaseRebalanceResult(
            oracle_ok=bool(out.oracle_ok),
            num_nodes=int(out.num_nodes),
            num_lines=int(out.num_lines),
            nodes_rephased=int(out.nodes_rephased),
            vuf_before_pct=float(out.vuf_before_pct),
            vuf_after_pct=float(out.vuf_after_pct),
            vuf_reduction_pct=float(out.vuf_reduction_pct),
            loss_before_kw=float(out.loss_before_kw),
            loss_after_kw=float(out.loss_after_kw),
            loss_reduction_pct=float(out.loss_reduction_pct),
            min_v_after_pu=float(out.min_v_after_pu),
            max_v_after_pu=float(out.max_v_after_pu),
            max_mismatch_pu=float(out.max_mismatch_pu),
            runtime_ms=float(out.runtime_ms),
        )


__all__ = [
    "NorthStarGrid",
    "PowerFlowResult",
    "CPFResult",
    "WLSCyberResult",
    "HVDCHybridResult",
    "ThreePhaseRebalanceResult",
]
