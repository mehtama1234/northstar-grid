"""
NorthStar-Grid v11.0.0 — Zero-Dependency Python ctypes SDK
Wraps lib/libnorthstar_grid.so with exact C ABI v11 struct bindings
(100% backwards-compatible with all v5..v10 symbols).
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


class _NSModalResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("num_machines", ctypes.c_int32),
        ("base_states", ctypes.c_int32),
        ("pss_states", ctypes.c_int32),
        ("interarea_freq_hz", ctypes.c_double),
        ("damping_before_pct", ctypes.c_double),
        ("damping_after_pct", ctypes.c_double),
        ("best_k_pss", ctypes.c_double),
        ("max_eigen_residual", ctypes.c_double),
        ("max_part_sum_err", ctypes.c_double),
        ("eigen_speedup_x", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSDLROPFResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("branches", ctypes.c_int32),
        ("temp_violations", ctypes.c_int32),
        ("static_cost_per_hr", ctypes.c_double),
        ("dlr_cost_per_hr", ctypes.c_double),
        ("cost_savings_pct", ctypes.c_double),
        ("avg_ampacity_gain_pct", ctypes.c_double),
        ("max_conductor_temp_c", ctypes.c_double),
        ("max_heat_err_w_m", ctypes.c_double),
        ("dlr_kirchhoff_mis_pu", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSMicrogridBessResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("horizon_hours", ctypes.c_int32),
        ("naive_total_cost_usd", ctypes.c_double),
        ("opt_total_cost_usd", ctypes.c_double),
        ("opt_energy_cost_usd", ctypes.c_double),
        ("opt_demand_cost_usd", ctypes.c_double),
        ("cost_savings_pct", ctypes.c_double),
        ("naive_peak_grid_mw", ctypes.c_double),
        ("opt_peak_grid_mw", ctypes.c_double),
        ("peak_reduction_pct", ctypes.c_double),
        ("max_power_balance_err_mw", ctypes.c_double),
        ("max_soc_err_mwh", ctypes.c_double),
        ("end_soc_mwh", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSGfmVsmResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("gfl_violates_nadir", ctypes.c_int32),
        ("gfm_meets_grid_code", ctypes.c_int32),
        ("num_samples", ctypes.c_int32),
        ("gfl_nadir_hz", ctypes.c_double),
        ("gfl_max_rocof_hz_s", ctypes.c_double),
        ("gfl_final_hz", ctypes.c_double),
        ("gfm_nadir_hz", ctypes.c_double),
        ("gfm_max_rocof_hz_s", ctypes.c_double),
        ("gfm_final_hz", ctypes.c_double),
        ("max_traj_err_hz", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSHarmonicTHDResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("num_harmonics", ctypes.c_int32),
        ("num_filters", ctypes.c_int32),
        ("buses_violating_before", ctypes.c_int32),
        ("buses_violating_after", ctypes.c_int32),
        ("worst_bus_before", ctypes.c_int32),
        ("worst_bus_after", ctypes.c_int32),
        ("max_thd_before_pct", ctypes.c_double),
        ("max_thd_after_pct", ctypes.c_double),
        ("thd_reduction_pct", ctypes.c_double),
        ("total_filter_mvar", ctypes.c_double),
        ("max_unfiltered_res_pu", ctypes.c_double),
        ("max_filtered_res_pu", ctypes.c_double),
        ("fundamental_pf_mis_pu", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSBlackStartResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("num_steps", ctypes.c_int32),
        ("steps_passed", ctypes.c_int32),
        ("total_trips", ctypes.c_int32),
        ("total_load_mw", ctypes.c_double),
        ("total_critical_mw", ctypes.c_double),
        ("final_critical_pct", ctypes.c_double),
        ("final_total_pct", ctypes.c_double),
        ("worst_mismatch_pu", ctypes.c_double),
        ("min_v_pu", ctypes.c_double),
        ("max_v_pu", ctypes.c_double),
        ("max_line_loading_pct", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSLmpOpfResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("binding_thermal_lines", ctypes.c_int32),
        ("unconstrained_gens", ctypes.c_int32),
        ("total_cost_hr", ctypes.c_double),
        ("lambda_energy", ctypes.c_double),
        ("min_lmp", ctypes.c_double),
        ("max_lmp", ctypes.c_double),
        ("lmp_spread", ctypes.c_double),
        ("merchandising_surplus_hr", ctypes.c_double),
        ("congestion_rent_hr", ctypes.c_double),
        ("ac_max_mismatch_pu", ctypes.c_double),
        ("max_lmp_oracle_err", ctypes.c_double),
        ("max_kkt_err", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSShortCircuitResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("total_faults", ctypes.c_int32),
        ("faults_passed", ctypes.c_int32),
        ("breaker_violations", ctypes.c_int32),
        ("worst_fault_bus", ctypes.c_int32),
        ("worst_fault_type", ctypes.c_int32),
        ("_pad", ctypes.c_int32),
        ("system_max_fault_ka", ctypes.c_double),
        ("max_breaker_duty_pct", ctypes.c_double),
        ("min_breaker_margin_ka", ctypes.c_double),
        ("max_zbus_inv_err", ctypes.c_double),
        ("max_abc_i_err_pu", ctypes.c_double),
        ("max_abc_v_err_pu", ctypes.c_double),
        ("max_bolted_boundary_err_pu", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSVoltageCollapseVarResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("buses", ctypes.c_int32),
        ("weakest_bus", ctypes.c_int32),
        ("var_buses_used", ctypes.c_int32),
        ("base_lambda_max", ctypes.c_double),
        ("comp_lambda_max", ctypes.c_double),
        ("base_margin_mw", ctypes.c_double),
        ("comp_margin_mw", ctypes.c_double),
        ("margin_uplift_pct", ctypes.c_double),
        ("total_var_mvar", ctypes.c_double),
        ("weakest_v_base_pu", ctypes.c_double),
        ("sigma_min_base", ctypes.c_double),
        ("sigma_min_nose", ctypes.c_double),
        ("det_ratio_nose_over_base", ctypes.c_double),
        ("max_kirchhoff_mismatch_pu", ctypes.c_double),
        ("runtime_ms", ctypes.c_double),
    ]


class _NSMultiAreaAgcResult(ctypes.Structure):
    _fields_ = [
        ("oracle_ok", ctypes.c_int32),
        ("num_areas", ctypes.c_int32),
        ("nerc_bal001_ok", ctypes.c_int32),
        ("_pad", ctypes.c_int32),
        ("load_step_mw", ctypes.c_double),
        ("droop_nadir_hz", ctypes.c_double),
        ("droop_ss_freq_err_hz", ctypes.c_double),
        ("droop_ss_tie_mw", ctypes.c_double),
        ("agc_nadir_hz", ctypes.c_double),
        ("agc_ss_freq_err_hz", ctypes.c_double),
        ("agc_ss_ace_pu", ctypes.c_double),
        ("agc_ss_tie_mw", ctypes.c_double),
        ("max_traj_err", ctypes.c_double),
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


@dataclass(frozen=True)
class ModalStabilityResult:
    oracle_ok: bool
    num_machines: int
    base_states: int
    pss_states: int
    interarea_freq_hz: float
    damping_before_pct: float
    damping_after_pct: float
    best_k_pss: float
    max_eigen_residual: float
    max_part_sum_err: float
    eigen_speedup_x: float
    runtime_ms: float


@dataclass(frozen=True)
class DLROPFResult:
    oracle_ok: bool
    buses: int
    branches: int
    temp_violations: int
    static_cost_per_hr: float
    dlr_cost_per_hr: float
    cost_savings_pct: float
    avg_ampacity_gain_pct: float
    max_conductor_temp_c: float
    max_heat_err_w_m: float
    dlr_kirchhoff_mis_pu: float
    runtime_ms: float


@dataclass(frozen=True)
class MicrogridBessResult:
    oracle_ok: bool
    horizon_hours: int
    naive_total_cost_usd: float
    opt_total_cost_usd: float
    opt_energy_cost_usd: float
    opt_demand_cost_usd: float
    cost_savings_pct: float
    naive_peak_grid_mw: float
    opt_peak_grid_mw: float
    peak_reduction_pct: float
    max_power_balance_err_mw: float
    max_soc_err_mwh: float
    end_soc_mwh: float
    runtime_ms: float


@dataclass(frozen=True)
class GfmVsmResult:
    oracle_ok: bool
    gfl_violates_nadir: bool
    gfm_meets_grid_code: bool
    num_samples: int
    gfl_nadir_hz: float
    gfl_max_rocof_hz_s: float
    gfl_final_hz: float
    gfm_nadir_hz: float
    gfm_max_rocof_hz_s: float
    gfm_final_hz: float
    max_traj_err_hz: float
    runtime_ms: float


@dataclass(frozen=True)
class HarmonicTHDResult:
    oracle_ok: bool
    buses: int
    num_harmonics: int
    num_filters: int
    buses_violating_before: int
    buses_violating_after: int
    worst_bus_before: int
    worst_bus_after: int
    max_thd_before_pct: float
    max_thd_after_pct: float
    thd_reduction_pct: float
    total_filter_mvar: float
    max_unfiltered_res_pu: float
    max_filtered_res_pu: float
    fundamental_pf_mis_pu: float
    runtime_ms: float


@dataclass(frozen=True)
class BlackStartResult:
    oracle_ok: bool
    buses: int
    num_steps: int
    steps_passed: int
    total_trips: int
    total_load_mw: float
    total_critical_mw: float
    final_critical_pct: float
    final_total_pct: float
    worst_mismatch_pu: float
    min_v_pu: float
    max_v_pu: float
    max_line_loading_pct: float
    runtime_ms: float


@dataclass(frozen=True)
class LmpOpfResult:
    oracle_ok: bool
    buses: int
    binding_thermal_lines: int
    unconstrained_gens: int
    total_cost_hr: float
    lambda_energy: float
    min_lmp: float
    max_lmp: float
    lmp_spread: float
    merchandising_surplus_hr: float
    congestion_rent_hr: float
    ac_max_mismatch_pu: float
    max_lmp_oracle_err: float
    max_kkt_err: float
    runtime_ms: float


@dataclass(frozen=True)
class ShortCircuitResult:
    oracle_ok: bool
    buses: int
    total_faults: int
    faults_passed: int
    breaker_violations: int
    worst_fault_bus: int
    worst_fault_type: str
    system_max_fault_ka: float
    max_breaker_duty_pct: float
    min_breaker_margin_ka: float
    max_zbus_inv_err: float
    max_abc_i_err_pu: float
    max_abc_v_err_pu: float
    max_bolted_boundary_err_pu: float
    runtime_ms: float


@dataclass(frozen=True)
class VoltageCollapseVarResult:
    oracle_ok: bool
    buses: int
    weakest_bus: int
    var_buses_used: int
    base_lambda_max: float
    comp_lambda_max: float
    base_margin_mw: float
    comp_margin_mw: float
    margin_uplift_pct: float
    total_var_mvar: float
    weakest_v_base_pu: float
    sigma_min_base: float
    sigma_min_nose: float
    det_ratio_nose_over_base: float
    max_kirchhoff_mismatch_pu: float
    runtime_ms: float


@dataclass(frozen=True)
class MultiAreaAgcResult:
    oracle_ok: bool
    num_areas: int
    nerc_bal001_ok: bool
    load_step_mw: float
    droop_nadir_hz: float
    droop_ss_freq_err_hz: float
    droop_ss_tie_mw: float
    agc_nadir_hz: float
    agc_ss_freq_err_hz: float
    agc_ss_ace_pu: float
    agc_ss_tie_mw: float
    max_traj_err: float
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
    """Zero-dependency ctypes binding to libnorthstar_grid.so (ABI v11)."""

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

        self._lib.ns_grid_modal_pss_kundur.argtypes = [ctypes.POINTER(_NSModalResult)]
        self._lib.ns_grid_modal_pss_kundur.restype = ctypes.c_int32

        self._lib.ns_grid_dlr_opf_ieee30.argtypes = [ctypes.POINTER(_NSDLROPFResult)]
        self._lib.ns_grid_dlr_opf_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_microgrid_bess_100mw.argtypes = [
            ctypes.POINTER(_NSMicrogridBessResult)
        ]
        self._lib.ns_grid_microgrid_bess_100mw.restype = ctypes.c_int32

        self._lib.ns_grid_gfm_vsm_stability.argtypes = [ctypes.POINTER(_NSGfmVsmResult)]
        self._lib.ns_grid_gfm_vsm_stability.restype = ctypes.c_int32

        self._lib.ns_grid_harmonic_thd_ieee30.argtypes = [
            ctypes.POINTER(_NSHarmonicTHDResult)
        ]
        self._lib.ns_grid_harmonic_thd_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_blackstart_restore.argtypes = [
            ctypes.c_int32,
            ctypes.POINTER(_NSBlackStartResult),
        ]
        self._lib.ns_grid_blackstart_restore.restype = ctypes.c_int32

        self._lib.ns_grid_lmp_opf_ieee30.argtypes = [ctypes.POINTER(_NSLmpOpfResult)]
        self._lib.ns_grid_lmp_opf_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_short_circuit_ieee30.argtypes = [
            ctypes.POINTER(_NSShortCircuitResult)
        ]
        self._lib.ns_grid_short_circuit_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_voltage_collapse_cpf_ieee30.argtypes = [
            ctypes.POINTER(_NSVoltageCollapseVarResult)
        ]
        self._lib.ns_grid_voltage_collapse_cpf_ieee30.restype = ctypes.c_int32

        self._lib.ns_grid_multiarea_agc_bench.argtypes = [
            ctypes.POINTER(_NSMultiAreaAgcResult)
        ]
        self._lib.ns_grid_multiarea_agc_bench.restype = ctypes.c_int32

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

    def modal_pss_kundur(self) -> ModalStabilityResult:
        out = _NSModalResult()
        rc = self._lib.ns_grid_modal_pss_kundur(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_modal_pss_kundur failed with code {rc}")
        return ModalStabilityResult(
            oracle_ok=bool(out.oracle_ok),
            num_machines=int(out.num_machines),
            base_states=int(out.base_states),
            pss_states=int(out.pss_states),
            interarea_freq_hz=float(out.interarea_freq_hz),
            damping_before_pct=float(out.damping_before_pct),
            damping_after_pct=float(out.damping_after_pct),
            best_k_pss=float(out.best_k_pss),
            max_eigen_residual=float(out.max_eigen_residual),
            max_part_sum_err=float(out.max_part_sum_err),
            eigen_speedup_x=float(out.eigen_speedup_x),
            runtime_ms=float(out.runtime_ms),
        )

    def dlr_opf_ieee30(self) -> DLROPFResult:
        out = _NSDLROPFResult()
        rc = self._lib.ns_grid_dlr_opf_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_dlr_opf_ieee30 failed with code {rc}")
        return DLROPFResult(
            oracle_ok=bool(out.oracle_ok),
            buses=int(out.buses),
            branches=int(out.branches),
            temp_violations=int(out.temp_violations),
            static_cost_per_hr=float(out.static_cost_per_hr),
            dlr_cost_per_hr=float(out.dlr_cost_per_hr),
            cost_savings_pct=float(out.cost_savings_pct),
            avg_ampacity_gain_pct=float(out.avg_ampacity_gain_pct),
            max_conductor_temp_c=float(out.max_conductor_temp_c),
            max_heat_err_w_m=float(out.max_heat_err_w_m),
            dlr_kirchhoff_mis_pu=float(out.dlr_kirchhoff_mis_pu),
            runtime_ms=float(out.runtime_ms),
        )

    def microgrid_bess_100mw(self) -> MicrogridBessResult:
        out = _NSMicrogridBessResult()
        rc = self._lib.ns_grid_microgrid_bess_100mw(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_microgrid_bess_100mw failed with code {rc}")
        return MicrogridBessResult(
            oracle_ok=bool(out.oracle_ok),
            horizon_hours=int(out.horizon_hours),
            naive_total_cost_usd=float(out.naive_total_cost_usd),
            opt_total_cost_usd=float(out.opt_total_cost_usd),
            opt_energy_cost_usd=float(out.opt_energy_cost_usd),
            opt_demand_cost_usd=float(out.opt_demand_cost_usd),
            cost_savings_pct=float(out.cost_savings_pct),
            naive_peak_grid_mw=float(out.naive_peak_grid_mw),
            opt_peak_grid_mw=float(out.opt_peak_grid_mw),
            peak_reduction_pct=float(out.peak_reduction_pct),
            max_power_balance_err_mw=float(out.max_power_balance_err_mw),
            max_soc_err_mwh=float(out.max_soc_err_mwh),
            end_soc_mwh=float(out.end_soc_mwh),
            runtime_ms=float(out.runtime_ms),
        )

    def gfm_vsm_stability(self) -> GfmVsmResult:
        out = _NSGfmVsmResult()
        rc = self._lib.ns_grid_gfm_vsm_stability(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_gfm_vsm_stability failed with code {rc}")
        return GfmVsmResult(
            oracle_ok=bool(out.oracle_ok),
            gfl_violates_nadir=bool(out.gfl_violates_nadir),
            gfm_meets_grid_code=bool(out.gfm_meets_grid_code),
            num_samples=int(out.num_samples),
            gfl_nadir_hz=float(out.gfl_nadir_hz),
            gfl_max_rocof_hz_s=float(out.gfl_max_rocof_hz_s),
            gfl_final_hz=float(out.gfl_final_hz),
            gfm_nadir_hz=float(out.gfm_nadir_hz),
            gfm_max_rocof_hz_s=float(out.gfm_max_rocof_hz_s),
            gfm_final_hz=float(out.gfm_final_hz),
            max_traj_err_hz=float(out.max_traj_err_hz),
            runtime_ms=float(out.runtime_ms),
        )

    def harmonic_thd_ieee30(self) -> HarmonicTHDResult:
        out = _NSHarmonicTHDResult()
        rc = self._lib.ns_grid_harmonic_thd_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_harmonic_thd_ieee30 failed with code {rc}")
        return HarmonicTHDResult(
            oracle_ok=bool(out.oracle_ok),
            buses=int(out.buses),
            num_harmonics=int(out.num_harmonics),
            num_filters=int(out.num_filters),
            buses_violating_before=int(out.buses_violating_before),
            buses_violating_after=int(out.buses_violating_after),
            worst_bus_before=int(out.worst_bus_before),
            worst_bus_after=int(out.worst_bus_after),
            max_thd_before_pct=float(out.max_thd_before_pct),
            max_thd_after_pct=float(out.max_thd_after_pct),
            thd_reduction_pct=float(out.thd_reduction_pct),
            total_filter_mvar=float(out.total_filter_mvar),
            max_unfiltered_res_pu=float(out.max_unfiltered_res_pu),
            max_filtered_res_pu=float(out.max_filtered_res_pu),
            fundamental_pf_mis_pu=float(out.fundamental_pf_mis_pu),
            runtime_ms=float(out.runtime_ms),
        )

    def blackstart_restore(self, ieee_buses: int = 30) -> BlackStartResult:
        out = _NSBlackStartResult()
        rc = self._lib.ns_grid_blackstart_restore(
            ctypes.c_int32(ieee_buses), ctypes.byref(out)
        )
        if rc != 0:
            raise RuntimeError(
                f"ns_grid_blackstart_restore({ieee_buses}) failed with code {rc}"
            )
        return BlackStartResult(
            oracle_ok=bool(out.oracle_ok),
            buses=int(out.buses),
            num_steps=int(out.num_steps),
            steps_passed=int(out.steps_passed),
            total_trips=int(out.total_trips),
            total_load_mw=float(out.total_load_mw),
            total_critical_mw=float(out.total_critical_mw),
            final_critical_pct=float(out.final_critical_pct),
            final_total_pct=float(out.final_total_pct),
            worst_mismatch_pu=float(out.worst_mismatch_pu),
            min_v_pu=float(out.min_v_pu),
            max_v_pu=float(out.max_v_pu),
            max_line_loading_pct=float(out.max_line_loading_pct),
            runtime_ms=float(out.runtime_ms),
        )

    def lmp_opf_ieee30(self) -> LmpOpfResult:
        out = _NSLmpOpfResult()
        rc = self._lib.ns_grid_lmp_opf_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_lmp_opf_ieee30 failed with code {rc}")
        return LmpOpfResult(
            oracle_ok=bool(out.oracle_ok),
            buses=int(out.buses),
            binding_thermal_lines=int(out.binding_thermal_lines),
            unconstrained_gens=int(out.unconstrained_gens),
            total_cost_hr=float(out.total_cost_hr),
            lambda_energy=float(out.lambda_energy),
            min_lmp=float(out.min_lmp),
            max_lmp=float(out.max_lmp),
            lmp_spread=float(out.lmp_spread),
            merchandising_surplus_hr=float(out.merchandising_surplus_hr),
            congestion_rent_hr=float(out.congestion_rent_hr),
            ac_max_mismatch_pu=float(out.ac_max_mismatch_pu),
            max_lmp_oracle_err=float(out.max_lmp_oracle_err),
            max_kkt_err=float(out.max_kkt_err),
            runtime_ms=float(out.runtime_ms),
        )

    def short_circuit_ieee30(self) -> ShortCircuitResult:
        out = _NSShortCircuitResult()
        rc = self._lib.ns_grid_short_circuit_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_short_circuit_ieee30 failed with code {rc}")
        fault_names = {0: "3PH", 1: "SLG", 2: "LL", 3: "DLG"}
        return ShortCircuitResult(
            oracle_ok=bool(out.oracle_ok),
            buses=int(out.buses),
            total_faults=int(out.total_faults),
            faults_passed=int(out.faults_passed),
            breaker_violations=int(out.breaker_violations),
            worst_fault_bus=int(out.worst_fault_bus),
            worst_fault_type=fault_names.get(int(out.worst_fault_type), "UNKNOWN"),
            system_max_fault_ka=float(out.system_max_fault_ka),
            max_breaker_duty_pct=float(out.max_breaker_duty_pct),
            min_breaker_margin_ka=float(out.min_breaker_margin_ka),
            max_zbus_inv_err=float(out.max_zbus_inv_err),
            max_abc_i_err_pu=float(out.max_abc_i_err_pu),
            max_abc_v_err_pu=float(out.max_abc_v_err_pu),
            max_bolted_boundary_err_pu=float(out.max_bolted_boundary_err_pu),
            runtime_ms=float(out.runtime_ms),
        )

    def voltage_collapse_cpf_ieee30(self) -> VoltageCollapseVarResult:
        out = _NSVoltageCollapseVarResult()
        rc = self._lib.ns_grid_voltage_collapse_cpf_ieee30(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(
                f"ns_grid_voltage_collapse_cpf_ieee30 failed with code {rc}"
            )
        return VoltageCollapseVarResult(
            oracle_ok=bool(out.oracle_ok),
            buses=int(out.buses),
            weakest_bus=int(out.weakest_bus),
            var_buses_used=int(out.var_buses_used),
            base_lambda_max=float(out.base_lambda_max),
            comp_lambda_max=float(out.comp_lambda_max),
            base_margin_mw=float(out.base_margin_mw),
            comp_margin_mw=float(out.comp_margin_mw),
            margin_uplift_pct=float(out.margin_uplift_pct),
            total_var_mvar=float(out.total_var_mvar),
            weakest_v_base_pu=float(out.weakest_v_base_pu),
            sigma_min_base=float(out.sigma_min_base),
            sigma_min_nose=float(out.sigma_min_nose),
            det_ratio_nose_over_base=float(out.det_ratio_nose_over_base),
            max_kirchhoff_mismatch_pu=float(out.max_kirchhoff_mismatch_pu),
            runtime_ms=float(out.runtime_ms),
        )

    def multiarea_agc_bench(self) -> MultiAreaAgcResult:
        out = _NSMultiAreaAgcResult()
        rc = self._lib.ns_grid_multiarea_agc_bench(ctypes.byref(out))
        if rc != 0:
            raise RuntimeError(f"ns_grid_multiarea_agc_bench failed with code {rc}")
        return MultiAreaAgcResult(
            oracle_ok=bool(out.oracle_ok),
            num_areas=int(out.num_areas),
            nerc_bal001_ok=bool(out.nerc_bal001_ok),
            load_step_mw=float(out.load_step_mw),
            droop_nadir_hz=float(out.droop_nadir_hz),
            droop_ss_freq_err_hz=float(out.droop_ss_freq_err_hz),
            droop_ss_tie_mw=float(out.droop_ss_tie_mw),
            agc_nadir_hz=float(out.agc_nadir_hz),
            agc_ss_freq_err_hz=float(out.agc_ss_freq_err_hz),
            agc_ss_ace_pu=float(out.agc_ss_ace_pu),
            agc_ss_tie_mw=float(out.agc_ss_tie_mw),
            max_traj_err=float(out.max_traj_err),
            runtime_ms=float(out.runtime_ms),
        )


__all__ = [
    "NorthStarGrid",
    "PowerFlowResult",
    "CPFResult",
    "WLSCyberResult",
    "HVDCHybridResult",
    "ThreePhaseRebalanceResult",
    "ModalStabilityResult",
    "DLROPFResult",
    "MicrogridBessResult",
    "GfmVsmResult",
    "HarmonicTHDResult",
    "BlackStartResult",
    "LmpOpfResult",
    "ShortCircuitResult",
    "VoltageCollapseVarResult",
    "MultiAreaAgcResult",
]
