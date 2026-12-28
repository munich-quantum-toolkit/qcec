/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#include "EquivalenceCheckingManager.hpp"

#include "EquivalenceCriterion.hpp"
#include "ThreadSafeQueue.hpp"
#include "checker/dd/DDAlternatingChecker.hpp"
#include "checker/dd/DDConstructionChecker.hpp"
#include "checker/dd/DDHybridSchrodingerFeynmanChecker.hpp"
#include "checker/dd/DDSimulationChecker.hpp"
#include "checker/dd/simulation/StateType.hpp"
#include "checker/zx/ZXChecker.hpp"
#include "dd/ComplexNumbers.hpp"
#include "dd/DDDefinitions.hpp"
#include "dd/RealNumber.hpp"
#include "ir/Definitions.hpp"
#include "ir/Permutation.hpp"
#include "ir/QuantumComputation.hpp"
#include "ir/operations/NonUnitaryOperation.hpp"
#include "ir/operations/OpType.hpp"
#include "optimizer/EquivalenceCheckingOptimizer.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace ec {

namespace {
// MQT Core 3.12 shares one tolerance across all DD packages and workers.
class ScopedTolerance {
  static inline std::shared_mutex mutex;
  std::shared_lock<std::shared_mutex> shared{mutex};
  std::unique_lock<std::shared_mutex> exclusive{mutex, std::defer_lock};
  dd::fp previous{};

public:
  explicit ScopedTolerance(const dd::fp tolerance) {
    if (tolerance != dd::RealNumber::eps) {
      shared.unlock();
      exclusive.lock();
      previous = dd::RealNumber::eps;
      dd::ComplexNumbers::setTolerance(tolerance);
    }
  }

  ~ScopedTolerance() {
    if (exclusive.owns_lock()) {
      dd::RealNumber::eps = previous;
    }
  }
};

EquivalenceCriterion compareGlobalPhases(const qc::QuantumComputation& qc1,
                                         const qc::QuantumComputation& qc2,
                                         const double threshold) {
  const auto phaseDifference = qc1.getGlobalPhase() - qc2.getGlobalPhase();
  const auto realDifference = std::cos(phaseDifference) - 1.;
  const auto imaginaryDifference = std::sin(phaseDifference);
  return (realDifference * realDifference) +
                     (imaginaryDifference * imaginaryDifference) <=
                 threshold * threshold
             ? EquivalenceCriterion::Equivalent
             : EquivalenceCriterion::EquivalentUpToGlobalPhase;
}

void flattenCircuit(qc::QuantumComputation& circuit) {
  circuit.flattenOperations();
  const auto removed = std::ranges::remove_if(circuit, [&](const auto& op) {
    if (op->getType() == qc::GPhase && !op->isControlled() &&
        !op->isSymbolicOperation()) {
      circuit.gphase(std::remainder(op->getParameter().at(0), 2 * qc::PI));
      return true;
    }
    return op->getType() == qc::Barrier;
  });
  circuit.erase(removed.begin(), removed.end());
}

void normalizeMeasurementOutputs(qc::QuantumComputation& first,
                                 qc::QuantumComputation& second) {
  const auto needsNormalization = [](const qc::QuantumComputation& circuit) {
    return std::ranges::any_of(circuit.outputPermutation,
                               [&circuit](const auto& entry) {
                                 return entry.second >= circuit.getNqubits();
                               });
  };
  if (!needsNormalization(first) && !needsNormalization(second)) {
    return;
  }

  /// Require one-to-one terminal measurements matching the declared outputs.
  const auto measurementLabels = [](const qc::QuantumComputation& circuit) {
    std::set<qc::Qubit> measured;
    std::map<qc::Bit, qc::Qubit> labels;
    for (const auto& op : circuit) {
      if (op->getType() != qc::Measure) {
        if (op->getType() != qc::Barrier &&
            (op->isNonUnitaryOperation() ||
             std::ranges::any_of(
                 measured, [&op](const auto q) { return op->actsOn(q); }))) {
          throw std::invalid_argument(
              "Output normalization requires terminal measurements.");
        }
        continue;
      }
      const auto& measurement =
          dynamic_cast<const qc::NonUnitaryOperation&>(*op);
      for (size_t i = 0; i < measurement.getTargets().size(); ++i) {
        const auto qubit = measurement.getTargets()[i];
        const auto bit = measurement.getClassics()[i];
        const auto output = circuit.outputPermutation.find(qubit);
        if (!measured.insert(qubit).second || !labels.emplace(bit, 0).second ||
            output == circuit.outputPermutation.end() ||
            output->second != bit) {
          throw std::invalid_argument(
              "Output normalization requires one-to-one terminal measurements "
              "consistent with the output permutation.");
        }
      }
    }
    if (measured.size() != circuit.outputPermutation.size()) {
      throw std::invalid_argument(
          "Output normalization requires measurements for every output.");
    }
    return labels;
  };

  auto logicalOutputs = measurementLabels(first);
  if (logicalOutputs != measurementLabels(second)) {
    throw std::invalid_argument(
        "Cannot normalize output permutations with different classical "
        "measurement destinations.");
  }
  qc::Qubit next = 0;
  for (auto& [bit, logical] : logicalOutputs) {
    logical = next++;
  }
  /// Relabel both outputs together without changing classical instructions.
  for (auto* circuit : {&first, &second}) {
    auto& garbage = circuit->getGarbage();
    garbage.assign(circuit->getNqubits(), true);
    for (auto& [physical, logical] : circuit->outputPermutation) {
      logical = logicalOutputs.at(logical);
      garbage.at(logical) = false;
    }
  }
}

[[nodiscard]] bool canRemoveIdleQubit(const qc::QuantumComputation& circuit,
                                      const qc::Qubit q) {
  // An idle wire must map to itself or be absent from both sides of the output
  // map.
  const auto& outputs = circuit.outputPermutation;
  if (const auto it = outputs.find(q); it != outputs.end()) {
    return it->second == q;
  }
  return std::ranges::none_of(
      outputs, [q](const auto& entry) { return entry.second == q; });
}

void removeIdleQubit(qc::QuantumComputation& circuit, const qc::Qubit q) {
  circuit.removeQubit(q);
  if (q == circuit.getNqubits()) {
    return;
  }
  for (auto* layout : {&circuit.initialLayout, &circuit.outputPermutation}) {
    for (auto& [physical, logical] : *layout) {
      if (logical > q) {
        --logical;
      }
    }
  }
}

[[nodiscard]] bool isCompletePermutation(const qc::Permutation& permutation,
                                         const std::size_t nqubits) {
  if (permutation.size() != nqubits) {
    return false;
  }
  std::vector<bool> logicalQubits(nqubits, false);
  for (const auto& [physical, logical] : permutation) {
    static_cast<void>(physical);
    if (logical >= nqubits || logicalQubits.at(logical)) {
      return false;
    }
    logicalQubits.at(logical) = true;
  }
  return true;
}

void normalizeLayout(qc::QuantumComputation& circuit) {
  const auto nqubits = circuit.getNqubits();
  if (!isCompletePermutation(circuit.initialLayout, nqubits) ||
      !isCompletePermutation(circuit.outputPermutation, nqubits) ||
      !std::ranges::all_of(circuit.outputPermutation,
                           [&circuit](const auto& entry) {
                             return circuit.initialLayout.find(entry.first) !=
                                    circuit.initialLayout.end();
                           })) {
    throw std::invalid_argument(
        "The HSF checker requires complete initial and output permutations.");
  }
  detail::elidePermutations(circuit);
}

void materializeRelativePermutation(qc::QuantumComputation& qc1,
                                    qc::QuantumComputation& qc2) {
  normalizeLayout(qc1);
  normalizeLayout(qc2);

  /// A common output permutation cancels from Tr(U V^dagger). Apply P1^-1
  /// to both outputs so only P1^-1 P2 needs to be materialized on qc2.
  qc::Permutation inverse{};
  for (const auto& [physical, logical] : qc1.outputPermutation) {
    inverse.emplace(logical, physical);
  }
  for (auto& [physical, logical] : qc2.outputPermutation) {
    static_cast<void>(physical);
    logical = inverse.at(logical);
  }

  auto current = qc2.initialLayout;
  /// Track the inverse as well to avoid searching for each swap partner.
  inverse = current;
  const auto splitQubit = qc2.getNqubits() / 2U;
  for (const auto& [physical, goal] : qc2.outputPermutation) {
    const auto first = current.at(physical);
    if (first == goal) {
      continue;
    }
    const auto otherPhysical = inverse.at(goal);
    if ((first < splitQubit) == (goal < splitQubit)) {
      qc2.swap(first, goal);
    } else {
      qc2.cx(first, goal);
      qc2.cx(goal, first);
      qc2.cx(first, goal);
    }
    std::swap(current.at(physical), current.at(otherPhysical));
    inverse.at(first) = otherPhysical;
    inverse.at(goal) = physical;
  }
  qc1.outputPermutation = qc1.initialLayout;
  qc2.outputPermutation = qc2.initialLayout;
}

} // namespace

void EquivalenceCheckingManager::stripIdleQubits() {
  auto& largerCircuit = qc1.getNqubits() > qc2.getNqubits() ? qc1 : qc2;
  auto& smallerCircuit = qc1.getNqubits() > qc2.getNqubits() ? qc2 : qc1;
  std::vector<bool> used(largerCircuit.getNqubits());
  for (const auto* circuit : {&qc1, &qc2}) {
    for (const auto& op : *circuit) {
      for (const auto q : op->getUsedQubits()) {
        used.at(q) = true;
      }
    }
  }
  // Elision aligns both input layouts. Removing high indices first keeps
  // physical and logical indices equal for the remaining candidates.
  for (auto i = largerCircuit.getNqubits(); i > 0; --i) {
    const auto q = static_cast<qc::Qubit>(i - 1);
    if (used.at(q) || !canRemoveIdleQubit(largerCircuit, q)) {
      continue;
    }
    if (q < smallerCircuit.getNqubits()) {
      if (!canRemoveIdleQubit(smallerCircuit, q)) {
        continue;
      }
      removeIdleQubit(smallerCircuit, q);
    }
    removeIdleQubit(largerCircuit, q);
  }
}

void EquivalenceCheckingManager::setupAncillariesAndGarbage() {
  auto& largerCircuit =
      qc1.getNqubits() > qc2.getNqubits() ? this->qc1 : this->qc2;
  auto& smallerCircuit =
      qc1.getNqubits() > qc2.getNqubits() ? this->qc2 : this->qc1;
  const auto qubitDifference =
      largerCircuit.getNqubits() - smallerCircuit.getNqubits();

  if (qubitDifference == 0) {
    return;
  }

  std::vector<std::pair<qc::Qubit, std::optional<qc::Qubit>>> removed{};
  removed.reserve(qubitDifference);

  const auto nqubits = largerCircuit.getNqubits();
  std::vector<bool> garbage(nqubits);

  for (std::size_t i = 0; i < qubitDifference; ++i) {
    const auto logicalQubitIndex = largerCircuit.initialLayout.maxValue();
    garbage[logicalQubitIndex] =
        largerCircuit.logicalQubitIsGarbage(logicalQubitIndex);
    removed.push_back(largerCircuit.removeQubit(logicalQubitIndex));
  }

  // Idle-wire removal can leave gaps in the physical indices.
  const auto rend = removed.rend();
  for (auto it = removed.rbegin(); it != rend; ++it) {
    largerCircuit.addAncillaryQubit(it->first, it->second);
    // restore garbage
    if (garbage[largerCircuit.getNqubits() - 1]) {
      largerCircuit.setLogicalQubitGarbage(
          static_cast<qc::Qubit>(largerCircuit.getNqubits() - 1));
    }
    smallerCircuit.addAncillaryQubit(it->first, std::nullopt);
  }
}

void EquivalenceCheckingManager::runOptimizationPasses() {
  if (qc1.empty() && qc2.empty()) {
    detail::elidePermutations(qc1);
    detail::elidePermutations(qc2);
    return;
  }

  // Expose routing before validating measurement deferral.
  if (configuration.optimizations.reconstructSWAPs) {
    detail::swapReconstruction(qc1);
    detail::swapReconstruction(qc2);
  }

  const auto isDynamicCircuit1 = qc1.isDynamic();
  const auto isDynamicCircuit2 = qc2.isDynamic();
  if (isDynamicCircuit1 || isDynamicCircuit2) {
    if (configuration.optimizations.transformDynamicCircuit) {
      if ((isDynamicCircuit1 && !qc1.isVariableFree()) ||
          (isDynamicCircuit2 && !qc2.isVariableFree())) {
        throw std::invalid_argument(
            "Transforming symbolic dynamic circuits is not supported. "
            "Bind their parameters before verification.");
      }
      if (isDynamicCircuit1) {
        detail::eliminateResets(qc1);
        detail::elidePermutations(qc1);
        detail::deferMeasurements(qc1);
      }
      if (isDynamicCircuit2) {
        detail::eliminateResets(qc2);
        detail::elidePermutations(qc2);
        detail::deferMeasurements(qc2);
      }
    } else {
      throw std::runtime_error(
          "One of the circuits contains mid-circuit non-unitary primitives. "
          "To verify such circuits, the checker must be configured with "
          "`transformDynamicCircuit=true` (`transform_dynamic_circuit=True` "
          "in Python).");
    }
  }

  normalizeMeasurementOutputs(qc1, qc2);

  const auto normalize = [this](qc::QuantumComputation& circuit,
                                const bool dynamic) {
    if (configuration.optimizations.backpropagateOutputPermutation) {
      detail::backpropagateOutputPermutation(circuit);
    } else if (dynamic) {
      // Measurement deferral already uses logical qubits.
      return;
    }
    detail::elidePermutations(circuit);
  };
  normalize(qc1, isDynamicCircuit1);
  normalize(qc2, isDynamicCircuit2);

  // fuse consecutive single qubit gates into compound operations (includes some
  // simple cancellation rules).
  if (configuration.optimizations.fuseSingleQubitGates) {
    detail::singleQubitGateFusion(qc1);
    detail::singleQubitGateFusion(qc2);
  }

  // optionally remove diagonal gates before measurements
  if (configuration.optimizations.removeDiagonalGatesBeforeMeasure) {
    detail::removeDiagonalGatesBeforeMeasure(qc1);
    detail::removeDiagonalGatesBeforeMeasure(qc2);
  }

  if (configuration.optimizations.reorderOperations) {
    detail::reorderOperations(qc1);
    detail::reorderOperations(qc2);
  }

  // Dynamic circuit handling guarantees that all measurements are final.
  detail::removeFinalMeasurements(qc1);
  detail::removeFinalMeasurements(qc2);
}

void EquivalenceCheckingManager::validateAndNormalizeConfiguration() {
  if (!std::isfinite(configuration.functionality.traceThreshold) ||
      configuration.functionality.traceThreshold < 0.) {
    throw std::invalid_argument(
        "The exact trace threshold must be finite and non-negative.");
  }

  const auto& method = configuration.execution.method;
  if (method != "auto" && method != "alternating" && method != "construction" &&
      method != "simulation" && method != "zx" && method != "hsf") {
    throw std::invalid_argument("Unknown equivalence checking method: " +
                                method);
  }
  if (method != "auto") {
    if (method != "zx" && (!qc1.isVariableFree() || !qc2.isVariableFree())) {
      throw std::invalid_argument(
          "The selected method does not support symbolic circuits. "
          "Use method='auto' or 'zx', or bind the parameters.");
    }
    if (method == "zx") {
      if (configuration.functionality.checkPartialEquivalence) {
        throw std::invalid_argument(
            "The ZX method does not support partial equivalence.");
      }
      if (!ZXEquivalenceChecker::canHandle(qc1, qc2)) {
        throw std::invalid_argument(
            "The ZX method does not support these circuits.");
      }
    }
    if ((method == "zx" || method == "simulation") &&
        configuration.functionality.checkApproximateEquivalence) {
      throw std::invalid_argument(
          "Approximate equivalence requires method='alternating', "
          "'construction', or 'hsf'.");
    }
    if (method == "simulation" && configuration.simulation.maxSims == 0U) {
      throw std::invalid_argument(
          "The simulation method requires max_sims > 0.");
    }
  }

  if (configuration.shouldRunChecker("alternating") &&
      !DDAlternatingChecker::canHandle(
          qc1, qc2, configuration.functionality.checkPartialEquivalence)) {
    if (method != "auto") {
      throw std::invalid_argument(
          "The alternating method does not support these ancillary qubits.");
    }
    std::clog << "[QCEC] Warning: alternating checker cannot handle the "
                 "circuits. Falling back to construction checker.\n";
    configuration.execution.runAlternatingChecker = false;
    configuration.execution.runConstructionChecker = true;
  }

  if (!configuration.functionality.checkApproximateEquivalence) {
    if (configuration.shouldRunChecker("hsf")) {
      throw std::invalid_argument(
          "The HSF checker requires approximate equivalence checking.");
    }

    if (configuration.shouldRunChecker("simulation") &&
        configuration.simulation.stateType == StateType::ComputationalBasis) {
      const auto nq = qc1.getNqubitsWithoutAncillae();
      if (nq < 64U) {
        configuration.simulation.maxSims =
            std::min(configuration.simulation.maxSims, std::size_t{1} << nq);
      }
    }
    return;
  }

  const auto threshold =
      configuration.functionality.approximateCheckingThreshold;
  if (!std::isfinite(threshold) || threshold < 0. || threshold > 1.) {
    throw std::invalid_argument(
        "The approximate equivalence checking threshold must be finite and "
        "within [0, 1].");
  }

  if (configuration.functionality.checkPartialEquivalence) {
    throw std::invalid_argument(
        "Approximate and partial equivalence checking cannot be combined.");
  }

  if (!qc1.isVariableFree() || !qc2.isVariableFree()) {
    throw std::invalid_argument(
        "Approximate equivalence checking does not support symbolic "
        "circuits.");
  }

  // Idle qubits have already been stripped during preprocessing. Any remaining
  // ancillary or garbage qubit therefore represents a restricted input or an
  // ignored output, for which a full-space unitary process distance is not the
  // appropriate equivalence criterion.
  if (qc1.getNancillae() > 0U || qc2.getNancillae() > 0U ||
      qc1.getNgarbageQubits() > 0U || qc2.getNgarbageQubits() > 0U) {
    throw std::invalid_argument(
        "Approximate equivalence checking does not support ancillary or "
        "garbage qubits that remain after preprocessing.");
  }

  if (!configuration.shouldRunChecker("alternating") &&
      !configuration.shouldRunChecker("construction") &&
      !configuration.shouldRunChecker("hsf")) {
    throw std::invalid_argument(
        "Approximate equivalence checking requires the alternating, "
        "construction, or HSF decision diagram checker.");
  }

  if (configuration.shouldRunChecker("hsf")) {
    auto normalizedQc1 = qc1;
    auto normalizedQc2 = qc2;
    materializeRelativePermutation(normalizedQc1, normalizedQc2);

    if (!normalizedQc1.empty() || !normalizedQc2.empty()) {
      // The regular optimization pipeline may produce compound operations. The
      // HSF checker operates on the individual standard operations after all
      // layout, permutation, ancillary, and garbage handling is complete.
      normalizedQc1.flattenOperations();
      normalizedQc2.flattenOperations();
      static_cast<void>(DDHybridSchrodingerFeynmanChecker::validate(
          normalizedQc1, normalizedQc2));
    }

    qc1 = std::move(normalizedQc1);
    qc2 = std::move(normalizedQc2);
    return;
  }

  if (configuration.shouldRunChecker("simulation")) {
    std::clog
        << "[QCEC] Warning: the simulation checker does not implement the "
           "unitary process distance used for approximate equivalence "
           "checking and will be disabled.\n";
    configuration.simulation.maxSims = 0U;
  }

  if (configuration.shouldRunChecker("zx")) {
    std::clog << "[QCEC] Warning: the ZX checker cannot establish approximate "
                 "non-equivalence and will be disabled.\n";
    configuration.execution.runZXChecker = false;
  }
}

void EquivalenceCheckingManager::run() {
  const ScopedTolerance tolerance(configuration.execution.numericalTolerance);
  reset();
  done.store(false);

  if (configuration.shouldRunChecker("hsf")) {
    const auto start = std::chrono::steady_clock::now();
    validateAndNormalizeConfiguration();
    const auto end = std::chrono::steady_clock::now();
    results.preprocessingTime +=
        std::chrono::duration<double>(end - start).count();
  } else {
    validateAndNormalizeConfiguration();
  }

  const bool garbageQubitsPresent =
      qc1.getNgarbageQubits() > 0 || qc2.getNgarbageQubits() > 0;

  if (!configuration.anythingToExecute()) {
    std::clog << "Nothing to be executed. Check your configuration!\n";
    return;
  }

  if ((configuration.execution.method == "auto" ||
       configuration.execution.method == "hsf") &&
      qc1.getNqubits() == 0U && qc2.getNqubits() == 0U && qc1.empty() &&
      qc2.empty()) {
    results.equivalence = compareGlobalPhases(
        qc1, qc2, configuration.functionality.traceThreshold);
    markDone();
    return;
  }

  if (qc1.isVariableFree() && qc2.isVariableFree()) {
    if (configuration.execution.nthreads <= 1 ||
        configuration.onlySingleTask()) {
      checkSequential();
    } else {
      checkParallel();
    }
  } else {
    checkSymbolic();
  }

  if (qc1.empty() && qc2.empty() &&
      results.equivalence == EquivalenceCriterion::Equivalent) {
    results.equivalence = compareGlobalPhases(
        qc1, qc2, configuration.functionality.traceThreshold);
  }

  for (const auto& checker : checkers) {
    nlohmann::basic_json j{};
    checker->json(j);
    results.checkerResults.emplace_back(j);
  }

  if (!configuration.functionality.checkPartialEquivalence &&
      garbageQubitsPresent &&
      equivalence() == EquivalenceCriterion::NotEquivalent) {
    std::clog
        << "[QCEC] Warning: at least one of the circuits has garbage "
           "qubits, but partial equivalence checking is turned off. In "
           "order to take into account the garbage qubits, enable partial "
           "equivalence checking. Consult the documentation for more "
           "information.\n";
  }
}

EquivalenceCheckingManager::EquivalenceCheckingManager(
    // Circuits not passed by value and moved because this would cause slicing.
    // NOLINTNEXTLINE(modernize-pass-by-value)
    const qc::QuantumComputation& circ1, const qc::QuantumComputation& circ2,
    Configuration config)
    : qc1(circ1), qc2(circ2), configuration(std::move(config)),
      stateGenerator(configuration.simulation.seed) {
  const auto start = std::chrono::steady_clock::now();

  flattenCircuit(qc1);
  flattenCircuit(qc2);

  runOptimizationPasses();

  // strip away qubits that are not acted upon
  stripIdleQubits();

  // given that one circuit has more qubits than the other, the difference is
  // assumed to arise from ancillary qubits. adjust both circuits accordingly
  setupAncillariesAndGarbage();

  if (this->qc1.getNqubitsWithoutAncillae() !=
      this->qc2.getNqubitsWithoutAncillae()) {
    std::clog << "[QCEC] Warning: circuits have different number of primary "
                 "inputs! Proceed with caution!\n";
  }

  if (configuration.execution.setAllAncillaeGarbage) {
    for (qc::Qubit q = 0; q < qc1.getNqubits(); ++q) {
      if (qc1.logicalQubitIsAncillary(q)) {
        qc1.setLogicalQubitGarbage(q);
      }
    }
    for (qc::Qubit q = 0; q < qc2.getNqubits(); ++q) {
      if (qc2.logicalQubitIsAncillary(q)) {
        qc2.setLogicalQubitGarbage(q);
      }
    }
  }

  const auto end = std::chrono::steady_clock::now();
  setupTime = std::chrono::duration<double>(end - start).count();
  results.preprocessingTime = setupTime;
}

void EquivalenceCheckingManager::checkSequential() {
  const auto start = std::chrono::steady_clock::now();

  // in case a timeout is configured, a separate thread is started that sets
  // the `done` flag after the timeout has passed
  std::jthread timeoutThread{};
  if (configuration.execution.timeout > 0.) {
    timeoutThread = std::jthread([this, timeout = std::chrono::duration<double>(
                                            configuration.execution.timeout)] {
      bool finished{};
      {
        std::unique_lock doneLock(doneMutex);
        finished = doneCond.wait_for(doneLock, timeout,
                                     [this] { return done.load(); });
      }
      // if the thread has already finished within the timeout, nothing
      // has to be done
      if (!finished) {
        setAndSignalDone();
      }
    });
  }

  try {
    if (configuration.shouldRunChecker("simulation")) {
      auto* const simulationChecker = addChecker<DDSimulationChecker>();
      while (!simulationsFinished() && !done.load()) {
        // configure simulation based checker
        simulationChecker->setRandomInitialState(stateGenerator);

        // run the simulation
        ++results.startedSimulations;
        const auto result = simulationChecker->run();

        // An inconclusive simulation must not prevent other checkers from
        // running, for example after numerical collapse.
        if (result == EquivalenceCriterion::NoInformation) {
          break;
        }
        ++results.performedSimulations;

        // break if non-equivalence has been shown
        if (result == EquivalenceCriterion::NotEquivalent) {
          results.equivalence = EquivalenceCriterion::NotEquivalent;
          break;
        }

        // Otherwise, circuits are probably equivalent and execution can
        // continue
        results.equivalence = EquivalenceCriterion::ProbablyEquivalent;
      }

      // Circuits are non-equivalent
      if (results.equivalence == EquivalenceCriterion::NotEquivalent) {
        results.cexInput = simulationChecker->getInitialState();
        results.cexOutput1 = simulationChecker->getInternalState1();
        results.cexOutput2 = simulationChecker->getInternalState2();
        markDone();
      }

      // in case only simulations are performed and every single one is done,
      // everything is done
      if (configuration.onlySimulationCheckerConfigured() &&
          simulationsFinished()) {
        markDone();
      }
    }

    if (configuration.shouldRunChecker("alternating") && !done.load()) {
      auto* const alternatingChecker = addChecker<DDAlternatingChecker>();
      if (!done.load()) {
        const auto result = alternatingChecker->run();

        // if the alternating check produces a result, this is final
        if (result != EquivalenceCriterion::NoInformation) {
          results.equivalence = result;

          // everything is done
          markDone();
        }
      }
    }

    if (configuration.shouldRunChecker("construction") && !done.load()) {
      auto* const constructionChecker = addChecker<DDConstructionChecker>();
      if (!done.load()) {
        const auto result = constructionChecker->run();

        // if the construction check produces a result, this is final
        if (result != EquivalenceCriterion::NoInformation) {
          results.equivalence = result;

          // everything is done
          markDone();
        }
      }
    }

    if (configuration.shouldRunChecker("hsf") && !done.load()) {
      auto* const hsfChecker = addChecker<DDHybridSchrodingerFeynmanChecker>();
      if (!done.load()) {
        const auto result = hsfChecker->run();

        // if the hsf check produces a result, this is final
        if (result != EquivalenceCriterion::NoInformation) {
          results.equivalence = result;

          // everything is done
          markDone();
        }
      }
    }

    if (configuration.shouldRunChecker("zx") && !done.load()) {
      if (ZXEquivalenceChecker::canHandle(qc1, qc2)) {
        auto* const zxChecker = addChecker<ZXEquivalenceChecker>();
        if (!done.load()) {
          const auto result = zxChecker->run();

          // no matter the result, everything is done as this is the last check
          markDone();

          if (result == EquivalenceCriterion::Equivalent ||
              result == EquivalenceCriterion::EquivalentUpToGlobalPhase) {
            results.equivalence = result;
          } else if (result == EquivalenceCriterion::ProbablyNotEquivalent) {
            if (results.equivalence ==
                EquivalenceCriterion::ProbablyEquivalent) {
              std::clog
                  << "The ZX checker suggests that the circuits are not "
                     "equivalent, but the simulation checker suggests that "
                     "they are probably equivalent. Thus, no conclusion "
                     "can be drawn.\n";
              results.equivalence = EquivalenceCriterion::NoInformation;
            } else {
              results.equivalence = result;
            }
          } else {
            assert(result == EquivalenceCriterion::NoInformation);
            if (results.equivalence == EquivalenceCriterion::NoInformation) {
              std::clog
                  << "No checker was able to conclude anything about the "
                     "equivalence of the circuits!\n"
                  << "This can happen since the ZX checker is not complete in "
                     "general.\n"
                  << "Consider enabling other checkers to get more "
                     "information.\n";
            }
          }
        }
      } else if (configuration.onlyZXCheckerConfigured()) {
        std::clog
            << "Only ZX checker specified, but one of the circuits contains "
               "operations not supported by this checker! Exiting!\n";
        markDone();
        const std::scoped_lock lock(checkersMutex);
        checkers.clear();
        results.equivalence = EquivalenceCriterion::NoInformation;
      }
    }
  } catch (...) {
    markDone();
    throw;
  }

  // All configured checks have finished, including inconclusive checks.
  markDone();

  const auto end = std::chrono::steady_clock::now();
  results.checkTime = std::chrono::duration<double>(end - start).count();

  // appropriately join the timeout thread, if it was launched
  if (timeoutThread.joinable()) {
    timeoutThread.join();
  }
}

void EquivalenceCheckingManager::checkParallel() {
  const auto start = std::chrono::steady_clock::now();

  std::chrono::time_point<std::chrono::steady_clock,
                          std::chrono::duration<double>>
      deadline{};
  if (configuration.execution.timeout > 0.) {
    deadline =
        start + std::chrono::duration<double>(configuration.execution.timeout);
  }

  if (const auto threadLimit = std::thread::hardware_concurrency();
      threadLimit != 0U && configuration.execution.nthreads > threadLimit) {
    std::clog
        << "Trying to use more threads than the underlying architecture claims "
           "to support. Over-subscription might impact performance!\n";
  }
  const auto maxThreads = configuration.execution.nthreads;

  std::size_t tasksToExecute = 0U;
  if (configuration.shouldRunChecker("alternating")) {
    ++tasksToExecute;
  }
  if (configuration.shouldRunChecker("construction")) {
    ++tasksToExecute;
  }
  if (configuration.shouldRunChecker("simulation")) {
    tasksToExecute += configuration.simulation.maxSims;
  }
  if (configuration.shouldRunChecker("zx")) {
    if (ZXEquivalenceChecker::canHandle(qc1, qc2)) {
      ++tasksToExecute;
    } else {
      configuration.execution.runZXChecker = false;
    }
  }

  const auto effectiveThreads = std::min(maxThreads, tasksToExecute);

  // reserve space for as many equivalence checkers as there will be
  // parallel threads
  checkers.resize(effectiveThreads);

  // create a thread safe queue which is used to check for available results
  ThreadSafeQueue<std::size_t> queue{};
  std::vector<std::future<void>> futures(effectiveThreads);
  auto alternatingPending = configuration.shouldRunChecker("alternating");
  auto constructionPending = configuration.shouldRunChecker("construction");
  auto zxPending = configuration.shouldRunChecker("zx");

  const auto launchNextChecker = [&](const std::size_t id) {
    if (done.load() ||
        (!alternatingPending && !constructionPending && !zxPending &&
         (!configuration.shouldRunChecker("simulation") ||
          results.startedSimulations >= configuration.simulation.maxSims))) {
      return;
    }

    {
      const std::scoped_lock lock(checkersMutex);
      // Preserve completed checker results before reusing a worker slot.
      // Simulation checkers can reuse their DD package for further stimuli.
      if (checkers[id] &&
          dynamic_cast<DDSimulationChecker*>(checkers[id].get()) == nullptr) {
        nlohmann::basic_json<> result{};
        checkers[id]->json(result);
        results.checkerResults.emplace_back(std::move(result));
        checkers[id].reset();
      }
    }

    if (std::exchange(alternatingPending, false)) {
      futures[id] = asyncRunChecker<DDAlternatingChecker>(id, queue);
    } else if (std::exchange(constructionPending, false)) {
      futures[id] = asyncRunChecker<DDConstructionChecker>(id, queue);
    } else if (std::exchange(zxPending, false)) {
      futures[id] = asyncRunChecker<ZXEquivalenceChecker>(id, queue);
    } else {
      futures[id] = asyncRunChecker<DDSimulationChecker>(id, queue);
      ++results.startedSimulations;
    }
  };

  for (std::size_t id = 0U; id < effectiveThreads; ++id) {
    launchNextChecker(id);
  }

  // wait in a loop while no definitive result has been obtained
  while (!done.load() && std::ranges::any_of(futures, [](const auto& future) {
    return future.valid();
  })) {
    std::shared_ptr<std::size_t> completedID{};
    if (configuration.execution.timeout > 0.) {
      completedID = queue.waitAndPopUntil(deadline);
    } else {
      completedID = queue.waitAndPop();
    }

    // in case no completed ID has been returned this indicates a timeout
    // and the computation should stop
    if (!completedID) {
      setAndSignalDone();
      break;
    }

    // otherwise, a checker has finished its execution
    // get the result of the future (which should be ready)
    // this makes sure exceptions are thrown if necessary
    futures.at(*completedID).get();

    // in case non-equivalence has been shown, the execution can be stopped
    const auto* const checker = checkers.at(*completedID).get();
    const auto result = checker->getEquivalence();

    if (result == EquivalenceCriterion::NoInformation) {
      if (dynamic_cast<const DDSimulationChecker*>(checker) == nullptr) {
        launchNextChecker(*completedID);
      }
      continue;
    }

    if (result == EquivalenceCriterion::NotEquivalent) {
      setAndSignalDone();
      results.equivalence = result;

      // some special handling in case non-equivalence has been shown by a
      // simulation run
      if (const auto* const simulationChecker =
              dynamic_cast<const DDSimulationChecker*>(checker)) {
        ++results.performedSimulations;
        results.cexInput = simulationChecker->getInitialState();
        results.cexOutput1 = simulationChecker->getInternalState1();
        results.cexOutput2 = simulationChecker->getInternalState2();
      }
      break;
    }

    // the alternating and the construction checker provide definitive answers
    // once they finish
    if ((dynamic_cast<const DDAlternatingChecker*>(checker) != nullptr) ||
        (dynamic_cast<const DDConstructionChecker*>(checker) != nullptr)) {
      setAndSignalDone();
      results.equivalence = result;
      break;
    }

    if (dynamic_cast<const ZXEquivalenceChecker*>(checker) != nullptr) {
      if (result == EquivalenceCriterion::Equivalent ||
          result == EquivalenceCriterion::EquivalentUpToGlobalPhase) {
        setAndSignalDone();
        results.equivalence = result;
        break;
      }

      if (result == EquivalenceCriterion::ProbablyNotEquivalent) {
        if (results.equivalence == EquivalenceCriterion::ProbablyEquivalent) {
          if (simulationsFinished()) {
            std::clog << "The ZX checker suggests that the circuits are not "
                         "equivalent, but the simulation checker suggests that "
                         "they are probably equivalent. Thus, no conclusion "
                         "can be drawn.\n";
            setAndSignalDone();
            results.equivalence = EquivalenceCriterion::NoInformation;
            break;
          }
          results.equivalence = result;
          launchNextChecker(*completedID);
          continue;
        }

        // update result if no information is known
        if (results.equivalence == EquivalenceCriterion::NoInformation) {
          results.equivalence = result;
          if (configuration.onlyZXCheckerConfigured()) {
            setAndSignalDone();
            break;
          }
          // Since the ZX checker is not complete, it cannot conclude
          // non-equivalence, but only suggest it. If the ZX checker is not the
          // only checker configured to run, the run continues uninterrupted.
          launchNextChecker(*completedID);
          continue;
        }
      }
    }

    // at this point, the only option is that this is a simulation checker
    if (dynamic_cast<const DDSimulationChecker*>(checker) != nullptr) {
      ++results.performedSimulations;

      // if no information is known, the successful simulation suggests that
      // both circuits are likely to be equivalent.
      if (results.equivalence == EquivalenceCriterion::NoInformation) {
        results.equivalence = EquivalenceCriterion::ProbablyEquivalent;
      }

      if (simulationsFinished()) {
        if (configuration.onlySimulationCheckerConfigured()) {
          // if only simulations are performed and all of them are successful,
          // the circuits are most likely equivalent, and the procedure is done.
          setAndSignalDone();
          break;
        }

        if (results.equivalence ==
            EquivalenceCriterion::ProbablyNotEquivalent) {
          std::clog
              << "The ZX checker suggests that the circuits are not "
                 "equivalent, but the simulation checker suggests that they "
                 "are probably equivalent. Thus, no conclusion can be drawn.\n";
          setAndSignalDone();
          results.equivalence = EquivalenceCriterion::NoInformation;
          break;
        }
        // if all simulations finished and none of them showed non-equivalence,
        // the run continues uninterrupted.
        continue;
      }
    }
    launchNextChecker(*completedID);
  }

  // Inconclusive simulations can exhaust the workers before maxSims is reached.
  // Keep conflicting simulation and ZX evidence inconclusive in that case too.
  if (results.equivalence == EquivalenceCriterion::ProbablyNotEquivalent &&
      results.performedSimulations > 0U) {
    results.equivalence = EquivalenceCriterion::NoInformation;
  }
  markDone();

  const auto end = std::chrono::steady_clock::now();
  results.checkTime = std::chrono::duration<double>(end - start).count();

  // Futures are not explicitly waited for here, since the destructor of the
  // `std::future` object will block until the associated thread has finished.
  // If any thread is still stuck in a long-running operation, this might take a
  // while, but the program will terminate anyway. C++20 introduces
  // `std::jthread`, which allows to explicitly cancel a thread. This could be a
  // solution for the future to avoid this problem (and reduce the number of
  // `isDone` checks).
}

void EquivalenceCheckingManager::checkSymbolic() {
  const auto start = std::chrono::steady_clock::now();
  // in case a timeout is configured, a separate thread is started that
  // sets the `done` flag after the timeout has passed
  std::jthread timeoutThread{};
  if (configuration.execution.timeout > 0.) {
    timeoutThread = std::jthread([this, timeout = std::chrono::duration<double>(
                                            configuration.execution.timeout)] {
      bool finished{};
      {
        std::unique_lock doneLock(doneMutex);
        finished = doneCond.wait_for(doneLock, timeout,
                                     [this] { return done.load(); });
      }
      // if the thread has already finished within the timeout,
      // nothing has to be done
      if (!finished) {
        setAndSignalDone();
      }
    });
  }

  if (!done.load()) {
    if (ZXEquivalenceChecker::canHandle(qc1, qc2)) {
      auto* const zxChecker = addChecker<ZXEquivalenceChecker>();
      if (!done.load()) {
        EquivalenceCriterion result{};
        try {
          result = zxChecker->run();
        } catch (...) {
          markDone();
          throw;
        }
        results.equivalence = result;
        markDone();
      }
    } else {
      std::clog << "Checking symbolic circuits requires transformation "
                   "to ZX-diagram but one of the circuits contains "
                   "operations not supported by this checker! Exiting!"
                << '\n';
      markDone();
      const std::scoped_lock lock(checkersMutex);
      checkers.clear();
      results.equivalence = EquivalenceCriterion::NoInformation;
      return;
    }
  }
  const auto end = std::chrono::steady_clock::now();
  results.checkTime = std::chrono::duration<double>(end - start).count();
  // appropriately join the timeout thread, if it was launched
  if (timeoutThread.joinable()) {
    timeoutThread.join();
  }
}

nlohmann::json EquivalenceCheckingManager::Results::json() const {
  nlohmann::json res{};
  res["preprocessing_time"] = preprocessingTime;
  res["check_time"] = checkTime;
  res["equivalence"] = ec::toString(equivalence);

  if (startedSimulations > 0) {
    auto& sim = res["simulations"];
    sim["started"] = startedSimulations;
    sim["performed"] = performedSimulations;
  }
  auto& par = res["parameterized"];
  par["performed_instantiations"] = performedInstantiations;

  res["checkers"] = checkerResults;

  return res;
}
} // namespace ec
