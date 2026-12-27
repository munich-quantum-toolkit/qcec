# Upgrade Guide

This document describes breaking changes and how to upgrade. For a complete list
of changes including minor and patch releases, please refer to the
[changelog](CHANGELOG.md).

## [Unreleased]

### HSF selection

Replace `run_hsf_checker=True` with `method="hsf"` in Python and
`config.execution.runHSFChecker = true` with `config.execution.method = "hsf"`
in C++. Keep approximate equivalence checking enabled. Remove the flag if it was
false. An explicit method still takes precedence over the checker flags.

MQT QCEC compares the global phases directly when both circuits reduce to zero
qubits. A nontrivial HSF check still requires at least two qubits.

### Simulation budget

Replace `run_simulation_checker=False` with `max_sims=0` in Python and
`config.execution.runSimulationChecker = false` with
`config.simulation.maxSims = 0` in C++. In auto mode, a zero budget skips
simulator setup. Remove the flag if you use the default positive budget.

Restore a positive budget to enable simulations again, including after
`disable_all_checkers()`. The explicit `simulation` method still requires a
positive budget.

### Worker count

Replace `parallel=False` with `nthreads=1` in Python and
`config.execution.parallel = false` with `config.execution.nthreads = 1` in C++.
This also limits the HSF checker to one worker. If you enabled parallel
execution, remove the `parallel` setting and keep your thread count. Update
saved configurations in the same way.

### Alternating checker

MQT QCEC now uses the frontier scheme by default for the alternating checker. To
keep the previous schedule, pass
`alternating_scheme=ApplicationScheme.proportional` to `verify` in Python or set
`config.application.alternatingScheme = ec::ApplicationSchemeType::Proportional`
in C++. Explicit scheme selections still take precedence.

### Permutation elision

MQT QCEC now always applies the input layout and removes unconditional SWAPs
during preprocessing. Remove `elide_permutations` from Python calls and saved
configurations. In C++, remove assignments to
`config.optimizations.elidePermutations`. To inspect explicit SWAPs, use the
original circuit before passing it to the equivalence checking manager.

### ZX equivalence checks with rotation gates

Rerun checks involving R gates if the ZX checker was enabled. It could reflect
the rotation axis and report different circuits as equivalent.

If you rely on exact global phase, rerun ZX checks even for circuits without R
gates. MQT QCEC could lose a global phase when it combined diagrams or
simplified phase gadgets. It could also round a rotation angle and its half
independently and report a phase difference between identical operations.

### ZX equivalence checks with XXplusYY and XXminusYY gates

If you verified circuits containing XXplusYY or XXminusYY gates with the ZX
checker enabled, rerun those checks after upgrading. The ZX checker could treat
gates whose angles differ by 2π as identical. It could also reverse the sign of
a rotation and report different circuits as equivalent.

## [3.12.1]

### ZX equivalence checks with controlled rotations

If you verified circuits containing controlled rotations with the ZX checker
enabled, rerun those checks after upgrading. The ZX checker could discard a
relative phase when reducing rotation angles modulo 2π and incorrectly report
equivalence.

### ZX equivalence checks with negative controls

If you verified circuits with negative controls while the ZX checker was
enabled, rerun those checks after upgrading. This includes dynamic circuits
where deferring measurements turned a condition such as `if (c == 0)` into a
negative control. The ZX checker could treat negative controls as positive and
incorrectly report equivalence.

### ZX equivalence checks with ECR gates

If you previously verified circuits containing ECR gates with the ZX checker
enabled, rerun those checks after upgrading. The ZX checker could treat ECR as
the identity and incorrectly report equivalence.

### Python version queries

This release removes the attribute for querying the version of the Python
package, `mqt.qcec.__version__`. Use `importlib.metadata.version("mqt-qcec")` to
query the installed version.

## [3.12.0]

This release updates the minimum required `mqt-core` version to 3.12.0. Rebuild
C++ libraries and Python extensions against the MQT Core 3.12 shared-library
ABI.

### DD equivalence tolerance

For circuits without ancillary inputs, construction and alternating DD checkers
now interpret `trace_threshold` as a normalized Frobenius tolerance. If you
override `trace_threshold`, reassess your chosen value because the new tolerance
definition can change equivalence verdicts. Successful partial-equivalence
checks now return `equivalent`, including cases previously reported as
`equivalent_up_to_global_phase`.

## [3.11.0]

This release updates the minimum required `mqt-core` version to 3.11.0. Rebuild
C++ libraries and Python extensions against the MQT Core 3.11 shared-library
ABI.

MQT Core 3.11 also reduces memory overhead in its DD package. The effect on
runtime depends on the circuit and checker settings.

### Checker selection

This release adds the `method` option to select a single equivalence checker.
Use `method="alternating"`, `"construction"`, `"simulation"`, `"zx"`, or `"hsf"`
to select one checker. Explicit methods override the `run_*_checker` flags and
raise an error for unsupported circuits or configurations. The default
`method="auto"` preserves automatic selection and fallback. Set
`configuration.execution.method` for the equivalent configuration option.
Symbolic explicit ZX checks do not fall back to parameter instantiation.

### Compilation flow profiles

Compilation-flow profiles now support custom target gate sets. Use `basis_gates`
in `generate_profile` and `generate_profile_name` to generate and locate
profiles for other target gate sets. Existing default profile names are
unchanged.

`verify_compilation` now honors an explicit `profile` from keyword arguments or
configuration. Clear that value to use the bundled profile for the selected
optimization level.

### Dynamic circuits and output permutations

Dynamic circuit transformation now supports routing distinct logical states
through one physical measurement qubit. Enable it with
`transform_dynamic_circuit=True` and the default routing optimizations. After
reset elimination and routing, each measured logical state must map to one
classical bit. Reusing that state as a gate target without a reset remains
unsupported. Unconditional barriers do not affect these checks. Dynamic
transformation now derives observed outputs and garbage flags from measurements,
replacing manual garbage annotations.

For circuits that measure only some outputs, use
`check_partial_equivalence=True` to compare those measured outputs. Preserve a
compiler-provided input layout by leaving `backpropagate_output_permutation`
disabled.

### Numerical tolerance

The equivalence checker now rejects invalid `numerical_tolerance` settings
during construction. If you override the default, replace zero, negative,
subnormal, or non-finite values with a positive normal floating-point value.
Invalid settings raise `ValueError` in Python or `std::invalid_argument` in C++.

### Inconclusive results

DD checkers now return `no_information` when numerical error collapses a
decision diagram to zero. Treat this result as inconclusive. Other enabled
checkers can still provide a result.

### Parameterized circuits

Configured preprocessing now also applies to static parameterized circuits.
Symbolic dynamic circuits raise an error; bind their parameters before enabling
`transform_dynamic_circuit=True`.

## [3.10.2]

This release adds
`verify_with_hard_timeout(circuit1, circuit2, deadline=seconds)` for checks that
need forced termination. For normal checks, keep using
`verify(..., timeout=seconds)`. This cooperative timeout avoids starting a
worker for each check, but a long DD operation can delay cancellation. The
hard-timeout worker adds substantial latency, especially for Qiskit inputs. The
function accepts file paths, OpenQASM text, and Qiskit circuits, including mixed
inputs. Qiskit circuits require the `qiskit` extra and are serialized with QPY
before the deadline starts. `QuantumComputation` objects are not supported. The
function returns a JSON-style dictionary and raises `TimeoutError` when the
worker is terminated. The existing `verify` API and its result type are
unchanged.

## [3.10.1]

This release updates the minimum required `mqt-core` version to 3.10.1.

### CMake presets on Windows

All CMake presets now use Ninja. On Windows, remove `-windows` from preset names
when configuring, building, and testing:

| Previous preset   | Replacement |
| ----------------- | ----------- |
| `debug-windows`   | `debug`     |
| `release-windows` | `release`   |

Install Ninja and run CMake from a Visual Studio developer shell for the target
architecture. Use a new build directory if an existing directory uses the Visual
Studio generator.

## [3.10.0]

This release updates the minimum required `mqt-core` version to 3.10.0.

### Approximate equivalence checking

MQT QCEC now supports approximate equivalence checking based on the projective
Hilbert--Schmidt distance. For shallow circuits with few gates crossing a
horizontal cut, the optional hybrid Schrödinger--Feynman (HSF) checker can be
enabled with `check_approximate_equivalence=True` and `run_hsf_checker=True`.
Usage and limitations are described in the
[documentation](https://mqt.readthedocs.io/projects/qcec/stable/approximate_equivalence_checking.html).

### Dynamic circuits

When `transform_dynamic_circuit` is enabled, some previously accepted circuits
now raise an error. After resets have been eliminated, measurements must use a
one-to-one mapping between qubits and classical bits. Reset a measured qubit
before using it again as a gate target. Classical conditions must compare one
bit against 0 or 1 using equality.

### Compilation flow profiles

The deprecated `mode` argument of `generate_profile()` and `ancilla_mode`
argument of `verify_compilation()` have been removed. `AncillaMode` and the
`mode` argument of `generate_profile_name()` have also been removed. Remove
these arguments and any imports of `AncillaMode` from your code.

Profiles now depend only on the Qiskit optimization level. Profile generation
uses Qiskit's default synthesis for multi-controlled gates without additional
ancilla qubits. The recursion and v-chain profiles are no longer included. The
remaining profiles are named `qiskit_O0.profile` through `qiskit_O3.profile`;
update any paths that use the `_noancilla` suffix.

The `filepath` argument is now the second argument of `generate_profile()`. The
`configuration` argument is now the fourth argument of `verify_compilation()`.
Prefer passing these arguments by name:

```python
generate_profile(optimization_level=1, filepath=profile_directory)
verify_compilation(original, compiled, optimization_level=1, configuration=config)
```

### Qiskit 2.1 minimum

The minimum Qiskit version increases from **1.0.0 to 2.1.0**, dropping support
for all Qiskit 1.x releases and Qiskit 2.0. Upgrade Qiskit to 2.1.0 or newer.

### Python 3.11 and Stable ABI wheels

MQT QCEC now requires Python 3.11 or newer. Upgrade the Python environment
before installing this release.

MQT QCEC now publishes one `cp311-abi3` wheel for GIL-enabled CPython 3.11 and
newer. Free-threaded support starts with CPython 3.15 in a separate
`cp315-abi3t` wheel. MQT QCEC no longer publishes free-threaded CPython 3.13 or
3.14 wheels.

This release updates `nanobind` to 3.0.1, which changes the `nanobind` ABI.

### macOS support

MQT QCEC no longer supports x86 macOS. Use Apple silicon with macOS 13.3 or
newer. The new deployment target enables `std::format` in libc++.

### CMake 3.28 minimum

MQT QCEC now requires CMake 3.28 or newer. Upgrade CMake before building this
release.

## [3.9.0]

This release updates the minimum required `mqt-core` version to 3.9.0 and
`nanobind` to 2.15.0.

### ZX-calculus implementation

The ZX-calculus implementation that used to live in MQT Core is now part of MQT
QCEC. The ZX checker is configured and used exactly as before, so using MQT QCEC
requires no changes. However, `MQT::QCEC` no longer links `MQT::CoreZX`
publicly, so C++ projects that relied on getting MQT Core's ZX library
transitively must link it explicitly.

## [3.8.0]

This release updates the minimum required `mqt-core` version to 3.8.0.

## [3.7.0]

This release updates the minimum required `mqt-core` version to 3.7.0 as well as
the `nanobind` version to 2.13.0.

### CMake presets

[CMake presets] have been added to provide a standardized and reproducible way
to configure builds across different platforms. These presets are also used in
our CI.

On Unix systems, the `debug`, `release`, and `coverage` presets can be used to
configure, build, and test MQT QCEC.

```console
cmake --preset release
cmake --build --preset release
ctest --preset release
```

Additionally, the `lint` preset can be used to configure and build MQT QCEC in
preparation for a `clang-tidy` run.

If you are on Windows, use the `debug-windows` and `release-windows` presets.

## [3.6.0]

This release brings extended support for multi-controlled gates that was
introduced in <https://github.com/munich-quantum-toolkit/core/pull/1380> to the
ZX-calculus checker.

This release also updates the minimum required `mqt-core` version to 3.6.0 as
well as the `nanobind` version to 2.12.0.

## [3.5.0]

To comply with established guidelines for attribute names,
`mqt.qcec.pyqcec.StateType.random_1Q_basis` has been renamed to
`random_1q_basis`.

This release also updates the minimum required `mqt-core` version to 3.4.1 as
well as the `nanobind` version to 2.11.0.

## [3.4.0]

### Python wheels

This release contains two changes to the distributed wheels.

First, we have removed all wheels for Python 3.13t. Free-threading Python was
introduced as an experimental feature in Python 3.13. It became stable in Python
3.14.

Second, for Python 3.12+, we are now providing Stable ABI wheels instead of
separate version-specific wheels. This was enabled by migrating our Python
bindings from `pybind11` to `nanobind`.

Both of these changes were made in the interest of conserving PyPI space and
reducing CI/CD build times. The full list of wheels now reads:

- 3.10
- 3.11
- 3.12+ Stable ABI
- 3.14t

## [3.3.0]

### End of support for Python 3.9

Starting with this release, MQT QCEC no longer supports Python 3.9. This is in
line with the scheduled end of life of the version. As a result, MQT QCEC is no
longer tested under Python 3.9 and no longer ships Python 3.9 wheels.

## [3.2.0]

Testing previous versions of the `mqt-qcec` package built via `uv sync` or
simple `(uv) pip install .` generally failed due to binary incompatibility of
the `mqt-core` compiled extension packages and the `mqt-qcec` one. This required
building `mqt-core` from source and without build isolation to get a working
local setup. By using the latest `pybind11` release (`v3`), the binary
compatibility between extension modules compiled under different circumstances
(such as different compilers) has been greatly increased. As such, it is no
longer necessary to build `mqt-core` from source and without build isolation
when locally working on `mqt-qcec`. A simple `uv sync` is enough to successfully
run `pytest`.

The `ApplicationScheme`, `EquivalenceCriterion`, and `StateType` enums are now
exposed via `pybind11`'s new `py::native_enum`, which makes them compatible with
Python's `enum.Enum` class (PEP 435). As a result, the enums can no longer be
initialized using a string. Instead of `ApplicationScheme("sequential")` or
`"sequential"`, use `ApplicationScheme.sequential`.

Finally, the minimum required C++ version has been raised from C++17 to C++20.
The default compilers of our test systems support all relevant features of the
standard.

## [3.1.0]

Even tough this is not a breaking change, it is worth mentioning to developers
of MQT QCEC that all Python code (except tests) has been moved to the top-level
`python` directory. Furthermore, the C++ code for the Python bindings has been
moved to the top-level `bindings` directory.

## [3.0.0]

This major release introduces several breaking changes, including the removal of
deprecated features and the introduction of new APIs. The following paragraphs
describe the most important changes and how to adapt your code accordingly. We
intend to provide a more comprehensive migration guide for future releases.

The major change in this major release is the move to the MQT Core Python
package. This move allows us to make `qiskit` a fully optional dependency and
entirely rely on the MQT Core IR for representing circuits. Additionally, the
`mqt-core` Python package now ships all its C++ libraries as shared libraries so
that these need not be fetched or built as part of the build process. This was
tricky to achieve cross-platform, and you can find some more backstory in the
corresponding [PR](https://github.com/munich-quantum-toolkit/qcec/pulls/432). We
expect this integration to mature over the next few releases. If you encounter
any issues, please let us know.

Some internals of QCEC have been streamlined and refactored to improve the
overall code quality and maintainability. Most notably, counterexamples are now
returned as decision diagrams instead of dense arrays. This was made possible by
the move to the MQT Core Python package, which now also exposes the underlying
DD package to Python. The returned DDs have a
[`get_vector()`](https://mqt.readthedocs.io/projects/core/v3.0.2/api/mqt/core/dd/#mqt.core.dd.VectorDD.get_vector)
method that can be used to convert them to a dense array if needed.

MQT Core itself dropped support for several parsers in `v3.0.0`, including the
`.real`, `.qc`, `.tfc`, and `GRCS` parsers. The `.real` parser lives on as part
of the [MQT SyReC] project. All others have been removed without replacement.
Consequently, these input formats are no longer supported in MQT QCEC.

MQT QCEC has moved to the
[munich-quantum-toolkit](https://github.com/munich-quantum-toolkit) GitHub
organization under <https://github.com/munich-quantum-toolkit/qcec>. While most
links should be automatically redirected, please update any links in your code
to point to the new location. All links in the documentation have been updated
accordingly.

MQT QCEC now requires CMake 3.24 or higher. Most modern operating systems should
have this version available in their package manager. Alternatively, CMake can
be conveniently installed from PyPI using the
[`cmake`](https://pypi.org/project/cmake/) package.

<!-- Version links -->

[unreleased]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.12.1...HEAD
[3.12.1]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.12.0...v3.12.1
[3.12.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.11.0...v3.12.0
[3.11.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.10.2...v3.11.0
[3.10.2]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.10.1...v3.10.2
[3.10.1]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.10.0...v3.10.1
[3.10.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.9.0...v3.10.0
[3.9.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.8.0...v3.9.0
[3.8.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.7.0...v3.8.0
[3.7.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.6.0...v3.7.0
[3.6.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.5.0...v3.6.0
[3.5.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.4.0...v3.5.0
[3.4.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.3.0...v3.4.0
[3.3.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.2.0...v3.3.0
[3.2.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.1.0...v3.2.0
[3.1.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.0.0...v3.1.0
[3.0.0]: https://github.com/munich-quantum-toolkit/qcec/compare/v2.8.2...v3.0.0

<!-- Other links -->

[MQT SyReC]: https://github.com/munich-quantum-toolkit/syrec
[CMake presets]: https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html
