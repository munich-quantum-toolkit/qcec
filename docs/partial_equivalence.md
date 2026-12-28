---
file_format: mystnb
kernelspec:
  name: python3
mystnb:
  number_source_lines: true
---

# Partial Equivalence Checking

## Partial Equivalence vs. Total Equivalence

Different definitions of quantum circuit equivalence have been proposed, with
the most commonly used being total equivalence. Two circuits are considered
totally equivalent when their matrix representations are exactly the same.
However, it is often sufficient to consider observational equivalence, because
the only way to extract information from a quantum circuit is through
measurement. Therefore, partial equivalence has been defined, which is a weaker
equality than total equivalence. Two circuits are considered partially
equivalent if, for each possible input state, they have the same probabilities
for each measurement outcome. In particular, partial equivalence doesn't
consider qubits that are not measured or different phase angles for each
measurement.

This definition is especially useful for circuits that do not measure all of
their qubits at the end, or where some qubits are initialized to a certain value
at the beginning. We refer to the qubits that are initialized to a certain value
at the beginning of the computation as _ancillary_ qubits. Without loss of
generality, we assume that these qubits are initially set to $|0\rangle$. Any
other initial state can be reached from the $|0\rangle$ state by applying the
appropriate gates. The remaining qubits are the qubits that hold the input
state, and they are referred to as _data_ qubits.

Similarly, we differentiate between _measured_ and _garbage_ qubits. In order to
read the output at the end of a circuit, a measurement is performed on some
qubits, but not necessarily all of them. These qubits are the _measured_ qubits.
All qubits that are not measured are called the _garbage_ qubits. Their final
state doesn't influence the output we obtain from the computation.

For a circuit $C$ we denote $P(t | \psi, C)$ as the probability that the quantum
circuit $C$ collapses to state $|t\rangle$ upon a measurement on the measured
qubits, given that the data qubits have the initial state $|\psi\rangle$. Two
circuits $C_1$ and $C_2$ are considered partially equivalent if, for each
initial state $|\psi\rangle$ of the data qubits and each final state $|t\rangle$
of the measured qubits, it holds that $P(t|\psi, C_1) = P(t|\psi, C_2)$.

## Checking Partial Equivalence of Quantum Circuits

Partial equivalence checking is a bit more costly than regular equivalence
checking. It is necessary to reduce the contribution of garbage qubits and
normalize the phase of each measurement outcome. Therefore, it is not enabled by
default in QCEC. It can be activated using an option in the configuration
parameters. If the option `check_partial_equivalence` is set to `True`, the
equivalence checker will return `equivalent` not only for totally equivalent
circuits, but also for partially equivalent circuits. The result will be
`not_equivalent` if and only if the circuits are not partially equivalent. On
the other hand, if the option `check_partial_equivalence` is set to `False`,
then the equivalence checker considers total equivalence modulo ancillary
qubits. This means that the garbage qubits are considered as if they were
measured qubits, while ancillary qubits are set to zero, as in the partial
equivalence check. The equivalence checker will return `equivalent` for totally
equivalent circuits or `equivalent_up_to_global_phase` for circuits which differ
only in their global phase and `not_equivalent` for other circuits.

For a transpiled Qiskit circuit, keep `backpropagate_output_permutation=False`
(the default) to preserve the input layout supplied by Qiskit. Enabling partial
equivalence compares the measured outputs; it does not infer a new input layout.
For example:

```python
compiled = transpile(circuit, backend)
result = verify(circuit, compiled, check_partial_equivalence=True)
```

A circuit may route distinct logical states through one physical measurement
qubit using unconditional SWAPs. Enable `transform_dynamic_circuit=True` for
this case. MQT QCEC removes unconditional SWAPs before deferring measurements.
Keep `reconstruct_swaps=True` if SWAPs are decomposed into CX gates. Expand
custom gates before checking so the CX gates are visible to SWAP reconstruction.

Each measured logical state must have its own classical destination. Routing a
measured state is supported; targeting that state with a gate still requires a
reset first. Unconditional barriers, including those inside compound operations,
do not affect these restrictions. Dynamic transformation derives observed
outputs and garbage flags from measurements, replacing manual garbage
annotations.

The following is a summary of the behaviour of each type of equivalence checker
when the `check_partial_equivalence` option is set to `True`.

1. **Construction Equivalence Checker:** Without ancillary inputs, the checker
   forms the relative unitary and measures its weight outside diagonal blocks
   defined by the measured outputs. This preserves interference between data
   inputs. With ancillary inputs, the checker compares the measurement effects
   $A^\dagger P_y A$ for each joint outcome $y$. Here $A$ maps the allowed
   inputs to the full output state, and $P_y$ selects the rows for outcome $y$.
   The checker stores all effects in one block-diagonal matrix per circuit.

2. **Alternating Equivalence Checker:** The checker applies the circuits from
   opposite sides to construct their relative functionality. Without ancillary
   inputs, it uses the same measured-output block comparison as the construction
   checker. Both circuits may use the same ancillary inputs. They must agree on
   which inputs are ancillary. For the input maps $A$ and $B$, the checker forms
   $M = A B^\dagger$ and compares the measurement effects of $M$ and
   $M^\dagger M = B B^\dagger$. This preserves the distance between the effects
   of $A$ and $B$.

3. **Simulation Equivalence Checker:** The simulation checker computes a
   representation of the state vector resulting from simulating the circuit with
   certain initial states. Partial equivalence is enabled by summing up the
   contributions of garbage qubits.

4. **ZX-Calculus Equivalence Checker:** This checker can prove total
   equivalence, which implies partial equivalence. It fixes ancillary inputs to
   zero and compares all outputs, including garbage. If the check cannot prove
   equality with ancillary inputs, it returns no information.

+++

## Using MQT QCEC to Check for Partial Equivalence

Consider the following quantum circuit with three qubits, which are all data
qubits, but only one of them is measured.

```{code-cell} ipython3
from qiskit import QuantumCircuit

qc_lhs = QuantumCircuit(3, 1)
qc_lhs.cswap(1, 0, 2)
qc_lhs.h(0)
qc_lhs.z(2)
qc_lhs.cswap(1, 0, 2)
qc_lhs.measure(0, 0)

qc_lhs.draw(output="mpl", style="iqp")
```

Additionally, consider the following circuit, which only acts on two qubits.

```{code-cell} ipython3
qc_rhs = QuantumCircuit(3, 1)
qc_rhs.x(1)
qc_rhs.ch(1, 0)
qc_rhs.measure(0, 0)
qc_rhs.draw(output="mpl", style="iqp")
```

Then, these circuits are not totally equivalent, as can be shown using QCEC. The
library even emits a handy warning in this case that indicates that two circuits
have been shown to be non-equivalent, but at least one of the circuits does not
measure all its qubits (i.e., has garbage qubits) and partial equivalence
checking support has not been enabled.

```{code-cell} ipython3
from mqt.qcec import verify

verify(qc_lhs, qc_rhs)
```

However, both circuits are partially equivalent, because they have the same
probability distribution of measured values for any given initial input state.
This equality can be proven with QCEC by enabling the
`check_partial_equivalence` option:

```{code-cell} ipython3
verify(qc_lhs, qc_rhs, check_partial_equivalence=True)
```

Source: The definitions and example for partial equivalence are described in
{cite:p}`chen2022PartialEquivalenceChecking`.
