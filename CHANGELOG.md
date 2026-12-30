<!-- Entries in each category are sorted by merge time, with the latest PRs appearing first. -->

# Changelog

All notable changes to this project will be documented in this file.

The format is based on a mixture of [Keep a Changelog] and [Common Changelog].
This project adheres to [Semantic Versioning], with the exception that minor
releases may include breaking changes.

## [Unreleased]

### Changed

- ⚡ Speed up the frontier scheme by grouping successive gates that share a
  target ([#1240]) ([**@burgholzer**])
- ⚡ Avoid scanning the circuits once per wire during idle-wire removal
  ([#1233]) ([**@burgholzer**])
- ⚡ Avoid repeated wire scans when scheduling wide gates ([#1232])
  ([**@burgholzer**])
- ✨ Allow both circuits to use the same ancillary inputs during alternating
  partial verification ([#1231]) ([**@burgholzer**])
- ⚡ Schedule each gate from the dependencies on its wires to speed up operation
  reordering ([#1222]) ([**@burgholzer**])
- ⚡ Reduce manager setup time by seeding the simulation generator once
  ([#1218]) ([**@burgholzer**])
- ⚡ Fuse runs of single-qubit gates in linear time and keep unaffected runs
  fused after output cancellation ([#1216], [#1240]) ([**@burgholzer**])
- ⚡ Speed up preprocessing by removing final measurements in a single pass
  ([#1214]) ([**@burgholzer**])
- ✨ Use the frontier scheme by default in the alternating checker ([#1209])
  ([**@burgholzer**])

### Removed

- 🔥 Select HSF with `method="hsf"` and remove `run_hsf_checker`. HSF compares
  global phases directly when both circuits reduce to zero qubits ([#1217])
  ([**@burgholzer**])
- 🔥 Use a zero simulation budget to disable simulations in auto mode and remove
  `run_simulation_checker` ([#1215]) ([**@burgholzer**])
- 🔥 Use `nthreads` to control parallel execution and remove `parallel`
  ([#1213]) ([**@burgholzer**])
- 🔥 Remove the option to disable permutation elision and process SWAPs in one
  pass ([#1210]) ([**@burgholzer**])

### Fixed

- 🐛 Preserve localized phase differences when the alternating checker cancels
  common changes of basis ([#1240]) ([**@burgholzer**])
- 🐛 Reject small rotations above the projective distance threshold even when
  the trace rounds to one ([#1234]) ([**@burgholzer**])
- 🐛 Compare partial outputs correctly when circuits use different scratch wires
  ([#1230]) ([**@burgholzer**])
- 🐛 Keep ancillary inputs at zero in all simulation methods, including when
  they precede data wires ([#1229]) ([**@burgholzer**])
- 🐛 Isolate the numerical tolerance of each equivalence check ([#1228])
  ([**@burgholzer**])
- 🐛 Reset simulation counts and checker results on each manager run ([#1227])
  ([**@burgholzer**])
- 🐛 Reject negative and nonfinite trace thresholds for all methods ([#1226])
  ([**@burgholzer**])
- 🐛 Preserve the global phase of a rotation on a fixed ancillary input in the
  ZX checker ([#1225]) ([**@burgholzer**])
- 🐛 Prevent a crash when circuits of different widths share an idle wire
  ([#1224]) ([**@burgholzer**])
- 🐛 Include `set_all_ancillae_garbage` in configuration JSON and typed Python
  options ([#1221]) ([**@burgholzer**])
- 🐛 Preserve the phase of Y rotations and ignore numerical phase residue in the
  ZX checker ([#1212]) ([**@burgholzer**])
- 🐛 Preserve explicit global phase gates during preprocessing and ZX conversion
  ([#1211]) ([**@burgholzer**])
- 🐛 Respect tracked swaps when cancelling gates in the alternating checker
  ([#1208]) ([**@burgholzer**])
- 🐛 Preserve interference in partial checks with ancillary inputs ([#1203])
  ([**@burgholzer**])
- 🐛 Compare ancillary outputs in the ZX checker ([#1202]) ([**@burgholzer**])
- 🐛 Preserve small symbolic coefficients when combining ZX phases ([#1206])
  ([**@burgholzer**])
- 🐛 Report matching parameter samples as probable equivalence ([#1204])
  ([**@burgholzer**])
- 🐛 Account for circuit global phases and correct the ZX phase of Y ([#1205])
  ([**@burgholzer**])
- 🐛 Correct the R axis, XX±YY signs, and global phase in the ZX checker
  ([#1198]) ([**@burgholzer**])
- 🐛 Preserve the angle of XXplusYY and XXminusYY gates in the ZX checker
  ([#1197]) ([**@Arnav123-s**])

## [3.12.1] - 2026-12-24

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#3121)._

### Changed

- ⬆️ Update [munich-quantum-toolkit/workflows] to `v3.0.0` ([#1164])
  ([**@denialhaag**])
- ⬆️ Require Python 3.11.5 or newer ([#1146]) ([**@denialhaag**])

### Fixed

- 🐛 Preserve the relative phase of controlled rotations in the ZX checker
  ([#1191]) ([**@burgholzer**])
- 🐛 Preserve negative controls when translating gates to ZX diagrams ([#1176])
  ([**@burgholzer**])
- 🐛 Preserve the Pauli X echo when translating ECR gates to ZX diagrams
  ([#1155]) ([**@burgholzer**])

### Removed

- 🔥 Remove the attribute for querying the version of the Python package
  ([#1166]) ([**@denialhaag**])

## [3.12.0] - 2026-11-08

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#3120)._

### Changed

- ⬆️ Update `mqt-core` to version 3.12.0 ([#1135]) ([**@denialhaag**])

### Fixed

- 🐛 Use normalized Frobenius comparisons for full and partial DD equivalence
  without ancillas, preserving input coherences and bounding accumulated error
  ([#1135]) ([**@burgholzer**])

## [3.11.0] - 2026-10-09

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#3110)._

### Added

- ✨ Select a single equivalence checker with `method`; explicit selections
  reject unsupported configurations, while the default `auto` retains automatic
  fallback ([#1109]) ([**@burgholzer**])
- ✨ Generate compilation-flow profiles for custom target gate sets and use
  explicit profiles in `verify_compilation` ([#1107]) ([**@burgholzer**])

### Changed

- ⬆️ Update `mqt-core` to version 3.11.0 ([#1102]) ([**@burgholzer**])

### Fixed

- 🐛 Apply configured preprocessing to static parameterized circuits, preserving
  symbolic expressions during gate fusion. Reject dynamic transformation with
  unbound parameters ([#1108]) ([**@burgholzer**])
- 🐛 Compare remaining output permutations when preprocessing removes all gates
  ([#1108]) ([**@burgholzer**])
- 🐛 Ignore unconditional barriers when analyzing measurements, including those
  in compound operations ([#1106]) ([**@burgholzer**])
- 🐛 Support routing distinct logical outputs through one physical measurement
  qubit when transforming dynamic circuits ([#1106]) ([**@burgholzer**])
- 🐛 Normalize shared classical measurement destinations outside the qubit range
  before equivalence checking ([#1102]) ([**@burgholzer**])
- 🐛 Return `no_information` when a DD collapses to zero, avoiding incorrect
  equivalence verdicts. Continue with other enabled checkers after an
  inconclusive result, including checks waiting for a worker ([#1101])
  ([**@burgholzer**])

## [3.10.2] - 2026-10-05

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#3102)._

### Added

- ⏱️ Add hard-timeout verification for file paths, OpenQASM text, and Qiskit
  circuits ([#818]) ([**@burgholzer**])

### Fixed

- 🐛 Stop DD checkers at stage and gate boundaries after cancellation ([#1095])
  ([**@burgholzer**])

## [3.10.1] - 2026-09-29

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#3101)._

### Added

- 👷 Enable testing on Python 3.15 ([#1093]) ([**@denialhaag**])

### Changed

- ⬆️ Update `mqt-core` to version 3.10.1 ([#1088]) ([**@DongjaeLee-Dd2dD2**])
- ⬆️ Update `clang-tidy` to version 23 ([#1085]) ([**@denialhaag**])
- 🔧 Use Ninja and shared CMake presets on all platforms, removing `-windows`
  from preset names ([#1069]) ([**@denialhaag**])

### Fixed

- 🐛 Stop treating controlled RZ and RZZ gates as symmetric in their control and
  target qubits in the alternating checker ([#1088]) ([**@DongjaeLee-Dd2dD2**])

## [3.10.0] - 2026-09-08

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#3100)._

### Added

- ✨ Add hybrid Schrödinger--Feynman checker for approximate equivalence
  checking with reusable slice decision diagrams and relative output-permutation
  normalization ([#1043]) ([**@TeWas**], [**@denialhaag**], [**@burgholzer**])
- ✨ Add approximate equivalence checking based on the projective
  Hilbert--Schmidt distance ([#443]) ([**@TeWas**], [**@denialhaag**])

### Changed

- 💥 Require CMake 3.28 or newer for source builds and embedded projects
  ([#1063]) ([**@burgholzer**])
- ⬆️ Update `mqt-core` to version 3.10.0 ([#1060]) ([**@denialhaag**])
- ⬆️ Update `nanobind` to version 3.0.1 ([#1060]) ([**@denialhaag**])
- 💥 Require Python 3.11 or newer ([#1041]) ([**@denialhaag**])
- 📦 Publish one split-mode `cp311-abi3` wheel for GIL-enabled CPython 3.11 and
  newer ([#1060]) ([**@denialhaag**])
- 📦 Publish one `cp315-abi3t` wheel for free-threaded CPython 3.15 and newer
  ([#1060]) ([**@denialhaag**])
- 💥 Raise the minimum Qiskit version from 1.0.0 to 2.1.0 ([#1060])
  ([**@denialhaag**])
- ♻️ Own single-qubit gate fusion and harden migrated dynamic-circuit
  transformations for nested compounds, repeated measurements,
  measurement-mapping validation, and non-contiguous layouts ([#1060])
  ([**@simon1hofmann**])
- 💥 Drop support for x86 macOS and stop publishing the respective wheels
  ([#1041]) ([**@denialhaag**])
- ⬆️ Raise the macOS deployment target to 13.3 to enable `std::format` in libc++
  ([#1041]) ([**@denialhaag**])
- ♻️ Own the equivalence-checking-specific circuit transformations ([#1040])
  ([**@simon1hofmann**])

### Removed

- 🗑️ Remove the `mode` arguments of `generate_profile()` and
  `generate_profile_name()`, the `ancilla_mode` argument of
  `verify_compilation()`, and `AncillaMode`. Compilation flow profiles now
  depend only on the optimization level ([#1066]) ([**@denialhaag**])

### Fixed

- 🐛 Make equivalence checker timeout and cancellation signaling thread-safe
  ([#1043]) ([**@denialhaag**])
- 🐛 Preserve an earlier repeated measurement when deferring measurements
  ([#1040]) ([**@simon1hofmann**])

## [3.9.0] - 2026-08-19

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#390)._

### Added

- 🐍 Start building CPython 3.15 wheels ([#1008]) ([**@denialhaag**])

### Changed

- ⬆️ Update `mqt-core` to version 3.9.0 ([#1030]) ([**@denialhaag**])
- ⬆️ Update `nanobind` to version 2.15.0 ([#1030]) ([**@denialhaag**])
- ➕ Depend on `nlohmann_json` directly instead of relying on `mqt-core` to
  provide it ([#1021]) ([**@denialhaag**])
- ♻️ Use explicit output qubit counts in tests ([#1019])
  ([**@simon1hofmann**])
- ♻️ Move the ZX-calculus implementation from MQT Core into QCEC and integrate
  its simplification directly with the equivalence checker ([#1018])
  ([**@burgholzer**])

## [3.8.0] - 2026-08-02

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#380)._

### Changed

- ⬆️ Update `mqt-core` to version 3.8.0 ([#1004]) ([**@denialhaag**])

## [3.7.0] - 2026-07-09

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#370)._

### Added

- 🚸 Add [CMake presets] to provide a standardized and reproducible way to
  configure builds ([#936]) ([**@denialhaag**])

### Changed

- ⬆️ Update `mqt-core` to version 3.7.0 ([#976]) ([**@denialhaag**])
- ⬆️ Update `nanobind` to version 2.13.0 ([#976]) ([**@denialhaag**])
- ⬆️ Update [munich-quantum-toolkit/workflows] to version `v2.0.1` ([#936])
  ([**@denialhaag**])

### Removed

- 📝 Remove support for generating LaTeX documentation ([#977])
  ([**@denialhaag**])

## [3.6.1] - 2026-05-21

### Fixed

- 🐛 Fix segfaults on permutation mismatches in the ZX checker ([#929])
  ([**@denialhaag**])

## [3.6.0] - 2026-05-13

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#360)._

### Added

- ✨ Add support for many multi-controlled gates to the ZX-calculus checker
  ([#907]) ([**@burgholzer**])

### Changed

- ⬆️ Update `mqt-core` to version 3.6.0 ([#907]) ([**@burgholzer**])
- ⬆️ Update `nanobind` to version 2.12.0 ([#907]) ([**@burgholzer**])

## [3.5.0] - 2026-02-02

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#350)._

### Changed

- ⬆️ Update `mqt-core` to version 3.4.1 ([#837]) ([**@denialhaag**])
- ⬆️ Update `nanobind` to version 2.11.0 ([#837]) ([**@denialhaag**])
- ♻️ Auto-generate `pyqcec.pyi` via `nanobind.stubgen` ([#831])
  ([**@denialhaag**])
- 🔧 Replace `mypy` with `ty` ([#775], [#825]) ([**@denialhaag**])

## [3.4.0] - 2026-01-13

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#340)._

### Changed

- ♻️ Migrate Python bindings from `pybind11` to `nanobind` ([#817])
  ([**@denialhaag**])
- 📦️ Provide Stable ABI wheels for Python 3.12+ ([#817]) ([**@denialhaag**])
- ⬆️ Bump minimum required `mqt-core` version to `3.4.0` ([#817])
  ([**@denialhaag**])
- 👷 Stop testing on `ubuntu-22.04` and `ubuntu-22.04-arm` runners ([#796])
  ([**@denialhaag**])
- 👷 Stop testing with `clang-19` and start testing with `clang-21` ([#796])
  ([**@denialhaag**])
- 👷 Fix macOS tests with Homebrew Clang via new
  `munich-quantum-toolkit/workflows` version ([#796]) ([**@denialhaag**])
- 👷 Re-enable macOS tests with GCC by disabling module scanning ([#796])
  ([**@denialhaag**])

### Removed

- 🔥 Remove wheel builds for Python 3.13t ([#796]) ([**@denialhaag**])

## [3.3.0] - 2025-10-14

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#330)._

### Added

- 👷 Enable testing on Python 3.14 ([#730]) ([**@denialhaag**])

### Changed

- ⬆️ Bump minimum required `mqt-core` version to `3.3.1` ([#735])
  ([**@denialhaag**])

### Removed

- 🔥 Drop support for Python 3.9 ([#704]) ([**@denialhaag**])

## [3.2.0] - 2025-08-01

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#320)._

### Added

- 🐍 Start building CPython 3.14 wheels ([#665]) ([**@denialhaag**])

### Changed

- ⬆️ Bump minimum required `mqt-core` version to `3.2.1` ([#668])
  ([**@denialhaag**])
- ⬆️ Bump minimum required `mqt-core` version to `3.2.0` ([#667])
  ([**@denialhaag**])
- ⬆️ Require C++20 ([#667]) ([**@denialhaag**])
- ✨ Expose enums to Python via `pybind11`'s new (`enum.Enum`-compatible)
  `py::native_enum` ([#663]) ([**@denialhaag**])

### Fixed

- 🚸 Increase binary compatibility between `mqt-qcec` and `mqt-core` ([#662])
  ([**@denialhaag**])

## [3.1.0] - 2025-07-11

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#310)._

### Changed

- ⬆️ Bump minimum required `mqt-core` version to `3.1.0` ([#646])
  ([**@denialhaag**])
- ⬆️ Bump minimum required `pybind11` version to `3.0.0` ([#646])
  ([**@denialhaag**])
- ♻️ Move the C++ code for the Python bindings to the top-level `bindings`
  directory ([#618]) ([**@denialhaag**])
- ♻️ Move all Python code (no tests) to the top-level `python` directory
  ([#618]) ([**@denialhaag**])
- 💥 ZX-calculus checker now reports that it can't handle circuits with
  non-garbage ancilla qubits ([#512]) ([**@pehamTom**])

### Deprecated

- 🗑️ Deprecate the `mode` argument of `generate_profile()` and the
  `ancilla_mode` argument of `verify_compilation()` ([#626]) ([**@denialhaag**])

### Fixed

- 🐛 Fix bug in ZX-calculus checker for circuits without data qubits ([#512])
  ([**@pehamTom**])

## [3.0.0] - 2025-05-05

_If you are upgrading: please see [`UPGRADING.md`](UPGRADING.md#300)._

### Added

- ✨ Support Qiskit 2.0+ ([#571]) ([**@burgholzer**])

### Changed

- 🚚 Move MQT QCEC to the [munich-quantum-toolkit] GitHub organization
- ♻️ Use the `mqt-core` Python package for handling circuits ([#432])
  ([**@burgholzer**])
- ♻️ Return counterexamples as decision diagrams instead of dense arrays
  ([#566]) ([**@burgholzer**])
- ♻️ Reduce and restructure public interface of the `EquivalenceCheckingManager`
  ([#566]) ([**@burgholzer**])
- ⬆️ Bump minimum required CMake version to `3.24.0` ([#582])
  ([**@burgholzer**])
- 📝 Rework existing project documentation ([#566]) ([**@burgholzer**])

### Removed

- 🔥 Remove support for `.real`, `.qc`, `.tfc`, and `GRCS` files ([#582])
  ([**@burgholzer**])
- 🔥 Remove several re-exports from the top-level `mqt-qcec` package ([#566])
  ([**@burgholzer**])

## [2.8.2] - 2025-02-18

_📚 Refer to the [GitHub Release Notes] for previous changelogs._

<!-- Version links -->

[unreleased]: https://github.com/munich-quantum-toolkit/qcec/compare/v3.12.1...HEAD
[3.12.1]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.12.1
[3.12.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.12.0
[3.11.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.11.0
[3.10.2]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.10.2
[3.10.1]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.10.1
[3.10.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.10.0
[3.9.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.9.0
[3.8.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.8.0
[3.7.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.7.0
[3.6.1]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.6.1
[3.6.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.6.0
[3.5.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.5.0
[3.4.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.4.0
[3.3.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.3.0
[3.2.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.2.0
[3.1.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.1.0
[3.0.0]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v3.0.0
[2.8.2]: https://github.com/munich-quantum-toolkit/qcec/releases/tag/v2.8.2

<!-- PR links (sorted by PR number in descending order) -->

[#1240]: https://github.com/munich-quantum-toolkit/qcec/pull/1240
[#1234]: https://github.com/munich-quantum-toolkit/qcec/pull/1234
[#1233]: https://github.com/munich-quantum-toolkit/qcec/pull/1233
[#1232]: https://github.com/munich-quantum-toolkit/qcec/pull/1232
[#1231]: https://github.com/munich-quantum-toolkit/qcec/pull/1231
[#1230]: https://github.com/munich-quantum-toolkit/qcec/pull/1230
[#1229]: https://github.com/munich-quantum-toolkit/qcec/pull/1229
[#1228]: https://github.com/munich-quantum-toolkit/qcec/pull/1228
[#1227]: https://github.com/munich-quantum-toolkit/qcec/pull/1227
[#1226]: https://github.com/munich-quantum-toolkit/qcec/pull/1226
[#1225]: https://github.com/munich-quantum-toolkit/qcec/pull/1225
[#1224]: https://github.com/munich-quantum-toolkit/qcec/pull/1224
[#1222]: https://github.com/munich-quantum-toolkit/qcec/pull/1222
[#1221]: https://github.com/munich-quantum-toolkit/qcec/pull/1221
[#1218]: https://github.com/munich-quantum-toolkit/qcec/pull/1218
[#1217]: https://github.com/munich-quantum-toolkit/qcec/pull/1217
[#1216]: https://github.com/munich-quantum-toolkit/qcec/pull/1216
[#1215]: https://github.com/munich-quantum-toolkit/qcec/pull/1215
[#1214]: https://github.com/munich-quantum-toolkit/qcec/pull/1214
[#1213]: https://github.com/munich-quantum-toolkit/qcec/pull/1213
[#1212]: https://github.com/munich-quantum-toolkit/qcec/pull/1212
[#1211]: https://github.com/munich-quantum-toolkit/qcec/pull/1211
[#1210]: https://github.com/munich-quantum-toolkit/qcec/pull/1210
[#1209]: https://github.com/munich-quantum-toolkit/qcec/pull/1209
[#1208]: https://github.com/munich-quantum-toolkit/qcec/pull/1208
[#1206]: https://github.com/munich-quantum-toolkit/qcec/pull/1206
[#1205]: https://github.com/munich-quantum-toolkit/qcec/pull/1205
[#1204]: https://github.com/munich-quantum-toolkit/qcec/pull/1204
[#1203]: https://github.com/munich-quantum-toolkit/qcec/pull/1203
[#1202]: https://github.com/munich-quantum-toolkit/qcec/pull/1202
[#1198]: https://github.com/munich-quantum-toolkit/qcec/pull/1198
[#1197]: https://github.com/munich-quantum-toolkit/qcec/pull/1197
[#1191]: https://github.com/munich-quantum-toolkit/qcec/pull/1191
[#1176]: https://github.com/munich-quantum-toolkit/qcec/pull/1176
[#1166]: https://github.com/munich-quantum-toolkit/qcec/pull/1166
[#1164]: https://github.com/munich-quantum-toolkit/qcec/pull/1164
[#1155]: https://github.com/munich-quantum-toolkit/qcec/pull/1155
[#1146]: https://github.com/munich-quantum-toolkit/qcec/pull/1146
[#1135]: https://github.com/munich-quantum-toolkit/qcec/pull/1135
[#1109]: https://github.com/munich-quantum-toolkit/qcec/pull/1109
[#1108]: https://github.com/munich-quantum-toolkit/qcec/pull/1108
[#1107]: https://github.com/munich-quantum-toolkit/qcec/pull/1107
[#1106]: https://github.com/munich-quantum-toolkit/qcec/pull/1106
[#1102]: https://github.com/munich-quantum-toolkit/qcec/pull/1102
[#1101]: https://github.com/munich-quantum-toolkit/qcec/pull/1101
[#1095]: https://github.com/munich-quantum-toolkit/qcec/pull/1095
[#1093]: https://github.com/munich-quantum-toolkit/qcec/pull/1093
[#1088]: https://github.com/munich-quantum-toolkit/qcec/pull/1088
[#1085]: https://github.com/munich-quantum-toolkit/qcec/pull/1085
[#1069]: https://github.com/munich-quantum-toolkit/qcec/pull/1069
[#1066]: https://github.com/munich-quantum-toolkit/qcec/pull/1066
[#1063]: https://github.com/munich-quantum-toolkit/qcec/pull/1063
[#1060]: https://github.com/munich-quantum-toolkit/qcec/pull/1060
[#1043]: https://github.com/munich-quantum-toolkit/qcec/pull/1043
[#1041]: https://github.com/munich-quantum-toolkit/qcec/pull/1041
[#1040]: https://github.com/munich-quantum-toolkit/qcec/pull/1040
[#1030]: https://github.com/munich-quantum-toolkit/qcec/pull/1030
[#1021]: https://github.com/munich-quantum-toolkit/qcec/pull/1021
[#1019]: https://github.com/munich-quantum-toolkit/qcec/pull/1019
[#1018]: https://github.com/munich-quantum-toolkit/qcec/pull/1018
[#1008]: https://github.com/munich-quantum-toolkit/qcec/pull/1008
[#1004]: https://github.com/munich-quantum-toolkit/qcec/pull/1004
[#977]: https://github.com/munich-quantum-toolkit/qcec/pull/977
[#976]: https://github.com/munich-quantum-toolkit/qcec/pull/976
[#936]: https://github.com/munich-quantum-toolkit/qcec/pull/936
[#929]: https://github.com/munich-quantum-toolkit/qcec/pull/929
[#907]: https://github.com/munich-quantum-toolkit/qcec/pull/907
[#837]: https://github.com/munich-quantum-toolkit/qcec/pull/837
[#831]: https://github.com/munich-quantum-toolkit/qcec/pull/831
[#825]: https://github.com/munich-quantum-toolkit/qcec/pull/825
[#818]: https://github.com/munich-quantum-toolkit/qcec/pull/818
[#817]: https://github.com/munich-quantum-toolkit/qcec/pull/817
[#796]: https://github.com/munich-quantum-toolkit/qcec/pull/796
[#775]: https://github.com/munich-quantum-toolkit/qcec/pull/775
[#735]: https://github.com/munich-quantum-toolkit/qcec/pull/735
[#730]: https://github.com/munich-quantum-toolkit/qcec/pull/730
[#704]: https://github.com/munich-quantum-toolkit/qcec/pull/704
[#668]: https://github.com/munich-quantum-toolkit/qcec/pull/668
[#667]: https://github.com/munich-quantum-toolkit/qcec/pull/667
[#665]: https://github.com/munich-quantum-toolkit/qcec/pull/663
[#663]: https://github.com/munich-quantum-toolkit/qcec/pull/663
[#662]: https://github.com/munich-quantum-toolkit/qcec/pull/662
[#646]: https://github.com/munich-quantum-toolkit/qcec/pull/646
[#626]: https://github.com/munich-quantum-toolkit/qcec/pull/626
[#618]: https://github.com/munich-quantum-toolkit/qcec/pull/618
[#582]: https://github.com/munich-quantum-toolkit/qcec/pull/582
[#571]: https://github.com/munich-quantum-toolkit/qcec/pull/571
[#566]: https://github.com/munich-quantum-toolkit/qcec/pull/566
[#512]: https://github.com/munich-quantum-toolkit/qcec/pull/512
[#443]: https://github.com/munich-quantum-toolkit/qcec/pull/443
[#432]: https://github.com/munich-quantum-toolkit/qcec/pull/432

<!-- Contributor -->

[**@burgholzer**]: https://github.com/burgholzer
[**@pehamTom**]: https://github.com/pehamTom
[**@denialhaag**]: https://github.com/denialhaag
[**@simon1hofmann**]: https://github.com/simon1hofmann
[**@TeWas**]: https://github.com/TeWas
[**@DongjaeLee-Dd2dD2**]: https://github.com/DongjaeLee-Dd2dD2
[**@Arnav123-s**]: https://github.com/Arnav123-s

<!-- General links -->

[Keep a Changelog]: https://keepachangelog.com/en/1.1.0/
[Common Changelog]: https://common-changelog.org
[Semantic Versioning]: https://semver.org/spec/v2.0.0.html
[GitHub Release Notes]: https://github.com/munich-quantum-toolkit/qcec/releases
[munich-quantum-toolkit]: https://github.com/munich-quantum-toolkit
[CMake presets]: https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html
[munich-quantum-toolkit/workflows]: https://github.com/munich-quantum-toolkit/workflows
