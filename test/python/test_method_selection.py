# Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
# Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
# All rights reserved.
#
# SPDX-License-Identifier: MIT
#
# Licensed under the MIT License

"""Test explicit checker selection and automatic fallback."""

from __future__ import annotations

from typing import TYPE_CHECKING

import pytest
from mqt.core import load
from mqt.core.ir import QuantumComputation
from qiskit.circuit import AncillaRegister, Parameter, QuantumCircuit

from mqt.qcec import verify, verify_compilation, verify_with_hard_timeout
from mqt.qcec.pyqcec import ApplicationScheme, Configuration, EquivalenceCheckingManager, EquivalenceCriterion

if TYPE_CHECKING:
    from mqt.qcec.configuration_options import ConfigurationOptions


@pytest.mark.parametrize("method", ["alternating", "construction", "simulation", "zx", "hsf"])
@pytest.mark.parametrize("nthreads", [1, 2])
def test_explicit_method(method: str, nthreads: int) -> None:
    """Test that an explicit method overrides conflicting checker flags."""
    circuit = QuantumCircuit(2)
    circuit.h(0)
    circuit.cx(0, 1)
    config = Configuration()
    config.execution.method = method
    result = verify(
        circuit,
        circuit,
        configuration=config,
        nthreads=nthreads,
        max_sims=2,
        run_construction_checker=True,
        run_alternating_checker=True,
        run_zx_checker=True,
        check_approximate_equivalence=method == "hsf",
    )
    assert result.considered_equivalent()
    checkers = result.json()["checkers"]
    assert checkers
    assert all(
        ("hybrid_schrodinger_feynman" if method == "hsf" else method) in checker["checker"].lower()
        for checker in checkers
    )


@pytest.mark.parametrize("method", ["alternating", "construction", "simulation", "hsf"])
def test_symbolic_dd_method_rejected(method: str) -> None:
    """Test rejection of symbolic circuits by explicit DD methods."""
    circuit = QuantumCircuit(1)
    circuit.rx(Parameter("theta"), 0)
    config = Configuration()
    config.execution.method = method
    with pytest.raises(ValueError, match="symbolic"):
        verify(circuit, circuit, configuration=config, check_approximate_equivalence=method == "hsf")


def test_symbolic_zx_does_not_instantiate() -> None:
    """Test that inconclusive explicit symbolic ZX checks do not instantiate parameters."""
    left = QuantumCircuit(1)
    left.rx(Parameter("theta"), 0)
    right = left.copy()
    right.h(0)
    result = verify(left, right, method="zx")
    assert result.performed_instantiations == 0
    assert all("zx" in checker["checker"].lower() for checker in result.json()["checkers"])


@pytest.mark.parametrize("method", ["zx", "simulation"])
def test_unsupported_approximate_method(method: str) -> None:
    """Test rejection of approximate equivalence by unsupported methods."""
    circuit = QuantumCircuit(1)
    circuit.h(0)
    config = Configuration()
    config.execution.method = method
    with pytest.raises(ValueError, match=r"[Aa]pproximate"):
        verify(circuit, circuit, configuration=config, check_approximate_equivalence=True)


def test_unsupported_zx_gate() -> None:
    """Test rejection of unsupported gates by explicit ZX checks."""
    circuit = QuantumComputation(4)
    circuit.mcy({0, 1, 2}, 3)
    with pytest.raises(ValueError, match="ZX"):
        verify(circuit, circuit, method="zx")


@pytest.mark.parametrize("nthreads", [1, 2])
def test_zero_simulation_budget(nthreads: int) -> None:
    """A disabled simulator must not validate its application scheme."""
    circuit = QuantumCircuit(1)
    circuit.h(0)
    result = verify(circuit, circuit, nthreads=nthreads, max_sims=0, simulation_scheme=ApplicationScheme.frontier)
    assert result.considered_equivalent()
    assert all("simulation" not in checker["checker"].lower() for checker in result.json()["checkers"])


def test_explicit_alternating_ancilla_rejected() -> None:
    """Test that only automatic selection falls back to construction checking."""
    circuit = QuantumCircuit(1)
    circuit.add_register(AncillaRegister(1))
    circuit.h(1)
    with pytest.raises(ValueError, match="alternating"):
        verify(circuit, circuit, method="alternating")
    assert verify(circuit, circuit, method="auto", max_sims=0, run_zx_checker=False).considered_equivalent()


@pytest.mark.parametrize(
    ("method", "options", "message"),
    [
        ("unknown", {}, "method"),
        ("simulation", {"max_sims": 0}, "max_sims"),
        ("hsf", {}, "approximate"),
        ("zx", {"check_partial_equivalence": True}, "partial"),
    ],
)
def test_unsupported_configuration(method: str, options: ConfigurationOptions, message: str) -> None:
    """Test validation of explicit selections for empty circuits."""
    circuit = QuantumCircuit(1)
    config = Configuration()
    config.execution.method = method
    with pytest.raises(ValueError, match=message):
        verify(circuit, circuit, configuration=config, **options)


def test_mutable_method() -> None:
    """Test method changes and simulation limits before execution."""
    circuit = QuantumCircuit(1)
    circuit.h(0)
    config = Configuration()
    assert config.execution.method == "auto"
    config.execution.method = "construction"
    config.simulation.max_sims = 100
    manager = EquivalenceCheckingManager(load(circuit), load(circuit), config)
    manager.configuration.execution.method = "simulation"
    manager.run()
    assert manager.results.considered_equivalent()
    assert manager.results.performed_simulations == 2
    assert manager.configuration.json()["execution"]["method"] == "simulation"

    manager = EquivalenceCheckingManager(load(circuit), load(circuit), config)
    manager.disable_all_checkers()
    manager.run()
    assert manager.results.equivalence == EquivalenceCriterion.no_information


def test_hard_timeout_method() -> None:
    """Test explicit method selection with hard-timeout verification."""
    circuit = QuantumCircuit(1)
    circuit.h(0)
    result = verify_with_hard_timeout(circuit, circuit, deadline=30, method="construction")
    assert result["equivalence"] == "equivalent"
    assert len(result["checkers"]) == 1
    assert "construction" in result["checkers"][0]["checker"].lower()


def test_zx_ancilla() -> None:
    """Compare active ancillary outputs after stripping idle wires."""
    original = QuantumCircuit(1)
    original.h(0)
    circuit = original.copy()
    circuit.add_register(AncillaRegister(1))
    assert verify(original, circuit, method="zx").equivalence == EquivalenceCriterion.equivalent

    circuit.h(1)
    assert verify(circuit, circuit, method="zx").considered_equivalent()
    other = circuit.copy()
    other.z(1)
    assert verify(circuit, other, method="zx").equivalence == EquivalenceCriterion.no_information


@pytest.mark.parametrize("method", ["alternating", "construction", "simulation", "zx"])
def test_empty_circuit_uses_explicit_checker(method: str) -> None:
    """Test explicit checker selection for empty circuits."""
    circuit = QuantumCircuit(1)
    config = Configuration()
    config.execution.method = method
    result = verify(circuit, circuit, configuration=config)
    assert result.considered_equivalent()
    assert len(result.json()["checkers"]) == 1


@pytest.mark.parametrize("method", ["construction", "simulation"])
def test_empty_circuit_rejects_unsupported_scheme(method: str) -> None:
    """Test application-scheme validation after preprocessing removes all gates."""
    circuit = QuantumCircuit(1)
    config = Configuration()
    config.execution.method = method
    config.application.construction_scheme = ApplicationScheme.lookahead
    config.application.simulation_scheme = ApplicationScheme.lookahead
    with pytest.raises(ValueError, match="Lookahead"):
        verify(circuit, circuit, configuration=config)


def test_compilation_method() -> None:
    """Test explicit checker selection in compilation verification."""
    circuit = QuantumCircuit(1)
    circuit.h(0)
    circuit.measure_all()
    result = verify_compilation(circuit, circuit, method="construction")
    assert result.considered_equivalent()
    assert result.json()["checkers"][0]["checker"] == "decision_diagram_construction"


@pytest.mark.parametrize("method", ["alternating", "construction", "zx"])
def test_circuit_global_phase(method: str) -> None:
    """Test preservation of global-phase results with explicit checkers."""
    circuit = QuantumCircuit(1)
    shifted = circuit.copy()
    shifted.global_phase = 0.375
    config = Configuration()
    config.execution.method = method
    result = verify(circuit, shifted, configuration=config)
    assert result.equivalence == EquivalenceCriterion.equivalent_up_to_global_phase

    circuit.h(0)
    shifted.h(0)
    assert (
        verify(circuit, shifted, configuration=config).equivalence == EquivalenceCriterion.equivalent_up_to_global_phase
    )

    qasm = 'OPENQASM 3.0; include "stdgates.inc"; qubit q; h q; gphase(0.375);'
    assert verify(qasm, shifted, configuration=config).equivalence == EquivalenceCriterion.equivalent

    # P(theta) = exp(i theta/2) RZ(theta).
    circuit.p(0.75, 0)
    shifted.rz(0.75, 0)
    assert verify(circuit, shifted, configuration=config).equivalence == EquivalenceCriterion.equivalent


def test_hsf_cut_requires_two_qubits() -> None:
    """HSF needs a cut only when preprocessing leaves gates to check."""
    circuit = QuantumCircuit(2)
    assert verify(circuit, circuit, method="hsf", check_approximate_equivalence=True).considered_equivalent()
    circuit.h(0)
    with pytest.raises(ValueError, match="at least two qubits"):
        verify(circuit, circuit, method="hsf", check_approximate_equivalence=True)
